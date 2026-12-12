#include "retro_audio.hpp"

#include <android/log.h>
#include <algorithm>
#include <cmath>
#include <cstring>

#define LOG_TAG "HMBTN_AUDIO"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace retro {

namespace {
inline int16_t clamp16(double v) {
    if (v > 32767.0) return 32767;
    if (v < -32768.0) return -32768;
    return static_cast<int16_t>(std::lround(v));
}
} // namespace

Audio::~Audio() {
    shutdown();
}

bool Audio::init(int input_sample_rate) {
    shutdown();
    input_rate_ = input_sample_rate > 0 ? input_sample_rate : 44100;
    output_rate_ = 48000;
    phase_ = 0.0;
    have_prev_ = false;
    prev_l_ = prev_r_ = 0;
    ring_.assign(kRingFrames * 2, 0);
    read_frame_.store(0, std::memory_order_relaxed);
    write_frame_.store(0, std::memory_order_relaxed);

    AAudioStreamBuilder* builder = nullptr;
    if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK || !builder) {
        LOGE("AAudio_createStreamBuilder failed");
        return false;
    }
    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setSampleRate(builder, output_rate_);
    AAudioStreamBuilder_setChannelCount(builder, 2);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setDataCallback(builder, &Audio::data_callback, this);

    aaudio_result_t result = AAudioStreamBuilder_openStream(builder, &stream_);
    AAudioStreamBuilder_delete(builder);
    if (result != AAUDIO_OK || !stream_) {
        LOGE("AAudio openStream failed: %d", static_cast<int>(result));
        stream_ = nullptr;
        return false;
    }

    const int actual_rate = AAudioStream_getSampleRate(stream_);
    const int actual_channels = AAudioStream_getChannelCount(stream_);
    if (actual_rate > 0) output_rate_ = actual_rate;
    if (actual_channels != 2) {
        LOGE("AAudio returned %d channels (expected stereo)", actual_channels);
    }

    result = AAudioStream_requestStart(stream_);
    if (result != AAUDIO_OK) {
        LOGE("AAudio requestStart failed: %d", static_cast<int>(result));
        AAudioStream_close(stream_);
        stream_ = nullptr;
        return false;
    }

    running_.store(true, std::memory_order_release);
    LOGI("AAudio started: input=%d Hz output=%d Hz", input_rate_, output_rate_);
    return true;
}

void Audio::shutdown() {
    running_.store(false, std::memory_order_release);
    if (stream_) {
        AAudioStream_requestStop(stream_);
        AAudioStream_close(stream_);
        stream_ = nullptr;
    }
}

void Audio::push(const int16_t* frames, size_t frame_count) {
    if (!running_.load(std::memory_order_acquire) || !frames || frame_count == 0) return;

    const double step = static_cast<double>(input_rate_) /
                        static_cast<double>(output_rate_ > 0 ? output_rate_ : 48000);

    for (size_t i = 0; i < frame_count; ++i) {
        const int16_t l = frames[i * 2];
        const int16_t r = frames[i * 2 + 1];
        if (!have_prev_) {
            prev_l_ = l;
            prev_r_ = r;
            have_prev_ = true;
            phase_ = 0.0;
            continue;
        }

        while (phase_ < 1.0) {
            const double t = phase_;
            const int16_t out_l = clamp16(prev_l_ + (static_cast<double>(l) - prev_l_) * t);
            const int16_t out_r = clamp16(prev_r_ + (static_cast<double>(r) - prev_r_) * t);
            write_frame(out_l, out_r);
            phase_ += step;
        }
        phase_ -= 1.0;
        prev_l_ = l;
        prev_r_ = r;
    }
}

void Audio::write_frame(int16_t left, int16_t right) {
    uint64_t write = write_frame_.load(std::memory_order_relaxed);
    const uint64_t read = read_frame_.load(std::memory_order_acquire);
    if (write - read >= kRingFrames) {
        // The consumer fell far behind; drop the oldest frame to bound latency.
        read_frame_.store(write - kRingFrames + 1, std::memory_order_release);
    }
    const size_t index = static_cast<size_t>(write & kRingMask) * 2;
    ring_[index] = left;
    ring_[index + 1] = right;
    write_frame_.store(write + 1, std::memory_order_release);
}

aaudio_data_callback_result_t Audio::data_callback(AAudioStream* /*stream*/, void* user,
                                                   void* audio_data, int32_t num_frames) {
    auto* self = static_cast<Audio*>(user);
    self->fill(static_cast<int16_t*>(audio_data), num_frames);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

void Audio::fill(int16_t* out, int32_t num_frames) {
    if (!out || num_frames <= 0) return;
    const uint64_t read = read_frame_.load(std::memory_order_relaxed);
    const uint64_t write = write_frame_.load(std::memory_order_acquire);
    const uint64_t available = write - read;
    const int32_t to_copy = static_cast<int32_t>(
        std::min<uint64_t>(available, static_cast<uint64_t>(num_frames)));

    for (int32_t i = 0; i < to_copy; ++i) {
        const size_t index = static_cast<size_t>((read + i) & kRingMask) * 2;
        out[i * 2] = ring_[index];
        out[i * 2 + 1] = ring_[index + 1];
    }
    if (to_copy < num_frames) {
        std::memset(out + to_copy * 2, 0,
                    static_cast<size_t>(num_frames - to_copy) * 2 * sizeof(int16_t));
    }
    read_frame_.store(read + to_copy, std::memory_order_release);

    notify_status(to_copy < num_frames);
}

void Audio::notify_status(bool underrun) {
    if (!status_callback_) return;
    const uint64_t read = read_frame_.load(std::memory_order_relaxed);
    const uint64_t write = write_frame_.load(std::memory_order_acquire);
    const unsigned occupancy = static_cast<unsigned>(
        std::min<uint64_t>((write - read) * 100 / kRingFrames, 100));
    status_callback_(status_user_, true, occupancy, underrun);
}

} // namespace retro
