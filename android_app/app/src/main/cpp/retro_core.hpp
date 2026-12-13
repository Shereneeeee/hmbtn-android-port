#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "libretro.h"

namespace retro {

struct VideoFrame {
    const void* data = nullptr;
    unsigned width = 0;
    unsigned height = 0;
    size_t pitch = 0;
};

struct AvInfo {
    double fps = 60.0;
    double sample_rate = 44100.0;
    unsigned base_width = 320;
    unsigned base_height = 240;
    float aspect_ratio = 4.0f / 3.0f;
};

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

    bool load(const std::string& rom_path, const std::string& system_dir,
              const std::string& save_dir);
    void run();
    void unload();
    bool reset_core();

    void sync_memcard_to_disk(bool force = false);
    bool repair_memcard(std::string& out_status);
    bool save_state_file(const std::string& path);
    bool load_state_file(const std::string& path);
    bool export_memcard_file(const std::string& path);
    bool import_external_save(const std::string& src_path, std::string& out_status,
                              bool& out_needs_auto_continue);
    bool apply_hmbtn_cheat(int cheat_id, std::string& out_status);
    bool dump_system_ram(const std::string& dest_path);

    [[nodiscard]] bool loaded() const { return loaded_; }
    [[nodiscard]] const VideoFrame& frame() const { return frame_; }
    [[nodiscard]] const AvInfo& av_info() const { return av_info_; }
    [[nodiscard]] const std::string& save_dir() const { return save_dir_; }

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
    void ensure_memcard_formatted();

    std::string system_dir_;
    std::string save_dir_;

    VideoFrame frame_{};
    AvInfo av_info_{};
    bool loaded_ = false;
    bool initialized_ = false;
    bool frame_seen_ = false;
    uint64_t last_mc_hash_ = 0;
    unsigned mc_sync_counter_ = 0;

    VideoCallback video_callback_ = nullptr;
    void* video_user_ = nullptr;
    AudioCallback audio_callback_ = nullptr;
    void* audio_user_ = nullptr;
    InputCallback input_callback_ = nullptr;
    void* input_user_ = nullptr;
    AudioStatusCallback audio_status_callback_ = nullptr;
};

} // namespace retro
