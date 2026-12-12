#include "ps1_spu_aaudio.hpp"

#include <android/log.h>
#include <algorithm>
#include <cstring>

#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "PS1SPU", __VA_ARGS__)

namespace ps1 {

namespace {
constexpr int kFilterK0[5] = {0, 60, 115, 98, 122};
constexpr int kFilterK1[5] = {0, 0, -52, -55, -60};

inline int16_t clamp16(int32_t v) {
    return static_cast<int16_t>(std::clamp(v, -32768, 32767));
}
} // namespace

bool SpuAAudio::init(AAssetManager* mgr) {
    mgr_ = mgr;
    AAudioStreamBuilder* builder = nullptr;
    if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK || !builder) {
        LOGE("Failed to create AAudioStreamBuilder");
        return false;
    }
    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setSampleRate(builder, 37800);
    AAudioStreamBuilder_setChannelCount(builder, 2);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setDataCallback(builder, on_audio_ready, this);

    aaudio_result_t res = AAudioStreamBuilder_openStream(builder, &stream_);
    AAudioStreamBuilder_delete(builder);
    if (res != AAUDIO_OK || !stream_) {
        LOGE("AAudioStreamBuilder_openStream failed: %d", res);
        return false;
    }
    res = AAudioStream_requestStart(stream_);
    if (res != AAUDIO_OK) {
        LOGE("AAudioStream_requestStart failed: %d", res);
        return false;
    }
    return true;
}

void SpuAAudio::shutdown() {
    if (stream_) {
        AAudioStream_requestStop(stream_);
        AAudioStream_close(stream_);
        stream_ = nullptr;
    }
}

bool SpuAAudio::load_bgm_wav(const char* asset_path, bool loop) {
    if (!mgr_) return false;
    AAsset* asset = AAssetManager_open(mgr_, asset_path, AASSET_MODE_BUFFER);
    if (!asset) return false;
    const size_t size = static_cast<size_t>(AAsset_getLength(asset));
    std::vector<uint8_t> raw(size);
    AAsset_read(asset, raw.data(), size);
    AAsset_close(asset);

    if (size <= 44) return false;
    const size_t pcm_bytes = size - 44;
    std::lock_guard<std::mutex> lock(mutex_);
    bgm_pcm_.resize(pcm_bytes / sizeof(int16_t));
    std::memcpy(bgm_pcm_.data(), raw.data() + 44, pcm_bytes);
    bgm_cursor_ = 0;
    bgm_loop_ = loop;
    bgm_playing_ = !bgm_pcm_.empty();
    return bgm_playing_;
}

std::vector<int16_t> SpuAAudio::decode_ps_adpcm(const uint8_t* data, size_t len) {
    std::vector<int16_t> out;
    int32_t s1 = 0, s2 = 0;
    for (size_t off = 0; off + 16 <= len; off += 16) {
        const uint8_t predict_shift = data[off];
        const int shift = 12 - (predict_shift & 0x0Fu);
        const int filter = std::min(4, (predict_shift >> 4) & 0x07);
        const uint8_t flags = data[off + 1];
        if (flags == 0x07) break;

        for (int i = 0; i < 14; ++i) {
            const uint8_t b = data[off + 2 + i];
            for (int nib_idx = 0; nib_idx < 2; ++nib_idx) {
                int32_t nib = (nib_idx == 0) ? (b & 0x0F) : (b >> 4);
                if (nib >= 8) nib -= 16;
                int32_t sample = (shift >= 0) ? (nib << shift) : (nib >> -shift);
                sample += (s1 * kFilterK0[filter] + s2 * kFilterK1[filter] + 32) >> 6;
                const int16_t clamped = clamp16(sample);
                s2 = s1;
                s1 = clamped;
                out.push_back(clamped);
            }
        }
        if (flags & 0x01) break;
    }
    return out;
}

void SpuAAudio::play_adpcm_sfx(int voice_idx, const uint8_t* vag_data, size_t len, uint32_t sample_rate, float vol_l, float vol_r) {
    if (voice_idx < 0 || voice_idx >= 24 || !vag_data || len < 16) return;
    auto pcm = decode_ps_adpcm(vag_data, len);
    if (pcm.empty()) return;
    std::lock_guard<std::mutex> lock(mutex_);
    auto& v = voices_[voice_idx];
    v.pcm = std::move(pcm);
    v.cursor = 0.0;
    v.pitch_step = static_cast<double>(sample_rate) / 37800.0;
    v.vol_l = vol_l;
    v.vol_r = vol_r;
    v.loop = false;
    v.active = true;
}

void SpuAAudio::stop_voice(int voice_idx) {
    if (voice_idx < 0 || voice_idx >= 24) return;
    std::lock_guard<std::mutex> lock(mutex_);
    voices_[voice_idx].active = false;
}

void SpuAAudio::set_bgm_volume(float vol) {
    bgm_vol_.store(std::clamp(vol, 0.0f, 1.0f));
}

aaudio_data_callback_result_t SpuAAudio::on_audio_ready(AAudioStream* /*stream*/, void* user_data, void* audio_data, int32_t num_frames) {
    auto* self = static_cast<SpuAAudio*>(user_data);
    self->mix_frames(static_cast<int16_t*>(audio_data), num_frames);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

void SpuAAudio::mix_frames(int16_t* out, int32_t num_frames) {
    std::lock_guard<std::mutex> lock(mutex_);
    const float bgm_v = bgm_vol_.load();

    for (int32_t f = 0; f < num_frames; ++f) {
        float acc_l = 0.0f;
        float acc_r = 0.0f;

        if (bgm_playing_ && bgm_pcm_.size() >= 2) {
            acc_l += static_cast<float>(bgm_pcm_[bgm_cursor_]) * bgm_v;
            acc_r += static_cast<float>(bgm_pcm_[bgm_cursor_ + 1]) * bgm_v;
            bgm_cursor_ += 2;
            if (bgm_cursor_ + 1 >= bgm_pcm_.size()) {
                if (bgm_loop_) bgm_cursor_ = 0;
                else bgm_playing_ = false;
            }
        }

        for (auto& v : voices_) {
            if (!v.active) continue;
            const size_t idx = static_cast<size_t>(v.cursor);
            if (idx >= v.pcm.size()) {
                if (v.loop) {
                    v.cursor = 0.0;
                } else {
                    v.active = false;
                    continue;
                }
            }
            const float s = static_cast<float>(v.pcm[static_cast<size_t>(v.cursor)]);
            acc_l += s * v.vol_l;
            acc_r += s * v.vol_r;
            v.cursor += v.pitch_step;
        }

        out[f * 2 + 0] = clamp16(static_cast<int32_t>(acc_l));
        out[f * 2 + 1] = clamp16(static_cast<int32_t>(acc_r));
    }
}

} // namespace ps1
