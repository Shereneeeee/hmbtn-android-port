#pragma once

#include <aaudio/AAudio.h>
#include <android/asset_manager.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

namespace ps1 {

struct SpuVoice {
    bool active = false;
    std::vector<int16_t> pcm;
    double cursor = 0.0;
    double pitch_step = 1.0;
    float vol_l = 1.0f;
    float vol_r = 1.0f;
    bool loop = false;
};

/// AAudio 24-voice PS1 SPU software mixer (PS-ADPCM SFX + stereo BGM streaming).
class SpuAAudio {
public:
    bool init(AAssetManager* mgr);
    void shutdown();

    bool load_bgm_wav(const char* asset_path, bool loop = true);
    void play_adpcm_sfx(int voice_idx, const uint8_t* vag_data, size_t len, uint32_t sample_rate = 22050, float vol_l = 0.8f, float vol_r = 0.8f);
    void stop_voice(int voice_idx);
    void set_bgm_volume(float vol);

    static std::vector<int16_t> decode_ps_adpcm(const uint8_t* data, size_t len);

private:
    static aaudio_data_callback_result_t on_audio_ready(AAudioStream* stream, void* user_data, void* audio_data, int32_t num_frames);
    void mix_frames(int16_t* out, int32_t num_frames);

    AAssetManager* mgr_ = nullptr;
    AAudioStream* stream_ = nullptr;
    std::mutex mutex_;
    std::array<SpuVoice, 24> voices_{};
    std::vector<int16_t> bgm_pcm_;
    size_t bgm_cursor_ = 0;
    bool bgm_playing_ = false;
    bool bgm_loop_ = true;
    std::atomic<float> bgm_vol_{0.65f};
};

} // namespace ps1
