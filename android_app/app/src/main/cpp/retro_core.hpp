#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "libretro.h"

namespace retro {

/// Latest frame produced by the libretro core.
struct VideoFrame {
    const void* data = nullptr;
    unsigned width = 0;
    unsigned height = 0;
    size_t pitch = 0;
};

/// Timing/geometry reported by the core.
struct AvInfo {
    double fps = 60.0;
    double sample_rate = 44100.0;
    unsigned base_width = 320;
    unsigned base_height = 240;
    float aspect_ratio = 4.0f / 3.0f;
};

/// Thin, menu-less libretro frontend around the PCSX-ReARMed core.
///
/// The core is linked as `libretro.so` (retro_* exported symbols). This class
/// only implements the environment callbacks that PCSX-ReARMed needs for a
/// single, auto-booted disc image. There is deliberately no core menu, BIOS
/// picker, or content browser.
class Core {
public:
    using VideoCallback = void (*)(void* user, const VideoFrame& frame);
    using AudioCallback = size_t (*)(void* user, const int16_t* frames, size_t frame_count);
    using InputCallback = int16_t (*)(void* user, unsigned port, unsigned device,
                                      unsigned index, unsigned id);
    using AudioStatusCallback = retro_audio_buffer_status_callback_t;

    Core() = default;
    ~Core();

    Core(const Core&) = delete;
    Core& operator=(const Core&) = delete;

    /// Initializes the core and loads `rom_path` directly (no menu).
    bool load(const std::string& rom_path, const std::string& system_dir,
              const std::string& save_dir);

    /// Runs exactly one emulated frame.
    void run();

    /// Unloads the game and deinitializes the core. Safe to call twice.
    void unload();

    [[nodiscard]] bool loaded() const { return loaded_; }
    [[nodiscard]] const VideoFrame& frame() const { return frame_; }
    [[nodiscard]] const AvInfo& av_info() const { return av_info_; }

    void set_video_callback(VideoCallback fn, void* user) {
        video_callback_ = fn;
        video_user_ = user;
    }
    void set_audio_callback(AudioCallback fn, void* user) {
        audio_callback_ = fn;
        audio_user_ = user;
    }
    void set_input_callback(InputCallback fn, void* user) {
        input_callback_ = fn;
        input_user_ = user;
    }
    void set_audio_status_callback(AudioStatusCallback fn) {
        audio_status_callback_ = fn;
    }

    /// Called by the frontend audio sink to report occupancy to the core.
    void notify_audio_status(bool active, unsigned occupancy, bool underrun_likely) {
        if (audio_status_callback_) {
            audio_status_callback_(active, occupancy, underrun_likely);
        }
    }

private:
    static Core* instance_;

    static bool env_trampoline(unsigned cmd, void* data);
    static void video_trampoline(const void* data, unsigned width, unsigned height, size_t pitch);
    static void audio_sample_trampoline(int16_t left, int16_t right);
    static size_t audio_batch_trampoline(const int16_t* data, size_t frames);
    static void input_poll_trampoline();
    static int16_t input_state_trampoline(unsigned port, unsigned device, unsigned index,
                                          unsigned id);
    static void log_trampoline(enum retro_log_level level, const char* fmt, ...);

    bool environment(unsigned cmd, void* data);
    void update_av_info(const struct retro_system_av_info& info);

    std::string system_dir_;
    std::string save_dir_;

    VideoFrame frame_{};
    AvInfo av_info_{};
    bool loaded_ = false;
    bool initialized_ = false;
    bool frame_seen_ = false;

    VideoCallback video_callback_ = nullptr;
    void* video_user_ = nullptr;
    AudioCallback audio_callback_ = nullptr;
    void* audio_user_ = nullptr;
    InputCallback input_callback_ = nullptr;
    void* input_user_ = nullptr;
    AudioStatusCallback audio_status_callback_ = nullptr;
};

} // namespace retro
