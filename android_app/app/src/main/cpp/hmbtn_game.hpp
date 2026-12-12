#pragma once

#include <android/asset_manager.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "ps1_pad.hpp"
#include "ps1_touch_overlay.hpp"
#include "retro_audio.hpp"
#include "retro_core.hpp"

namespace hmbtn {

enum class LoadState {
    Idle,
    Preparing, // copying the ISO out of the APK
    Prepared,  // ISO ready, core not loaded yet
    Running,
    Error,
};

/// Owns the PCSX-ReARMed core and the assets -> internal storage bootstrap.
///
/// `start()` returns immediately and copies the bundled ISO on a worker
/// thread. The libretro core itself is initialized and loaded from the thread
/// that calls `tick()` (the GL thread), which is also the thread that runs
/// every frame, as libretro requires. Progress is published through
/// `progress()` and `state()`.
class GameRuntime {
public:
    GameRuntime() = default;
    ~GameRuntime();

    GameRuntime(const GameRuntime&) = delete;
    GameRuntime& operator=(const GameRuntime&) = delete;

    bool start(AAssetManager* mgr, const std::string& internal_dir);
    void stop();

    /// Advances the emulation by one frame when running. Also performs the
    /// deferred core load once the ISO copy has finished. Must be called with
    /// the GL context current.
    void tick();

    [[nodiscard]] LoadState state() const { return state_.load(std::memory_order_acquire); }
    [[nodiscard]] float progress() const { return progress_.load(std::memory_order_relaxed); }
    [[nodiscard]] std::string error() const;
    [[nodiscard]] bool has_frame() const { return has_frame_; }
    [[nodiscard]] bool is_started() const { return started_; }
    void set_paused(bool paused);
    void queue_import_save(const std::string& temp_path);
    bool quick_save(std::string& out_msg);
    bool quick_load(std::string& out_msg);
    bool export_saves(const std::string& ext_dir, std::string& out_mc_path, std::string& out_st_path);
    bool apply_dev_cheat(int cheat_id, std::string& out_msg);
    bool dump_ram(const std::string& ext_dir, std::string& out_ram_path);
    void queue_import_save(const std::string& temp_path);
    bool quick_save(std::string& out_msg);
    bool quick_load(std::string& out_msg);
    bool export_saves(const std::string& ext_dir, std::string& out_mc_path, std::string& out_st_path);
    bool apply_dev_cheat(int cheat_id, std::string& out_msg);
    bool dump_ram(const std::string& ext_dir, std::string& out_ram_path);

    [[nodiscard]] const retro::VideoFrame& frame() const { return core_.frame(); }
    [[nodiscard]] const retro::AvInfo& av_info() const { return core_.av_info(); }

    ps1::PadState& pad() { return pad_; }
    ps1::TouchOverlay& touch_overlay() { return touch_; }

private:
    void worker_main(AAssetManager* mgr, std::string internal_dir);
    void set_error(const std::string& message);
    bool load_core_locked();

    static int16_t input_trampoline(void* user, unsigned port, unsigned device,
                                    unsigned index, unsigned id);
    static void audio_status_trampoline(void* user, bool active, unsigned occupancy,
                                        bool underrun_likely);

    retro::Core core_;
    retro::Audio audio_;
    ps1::PadState pad_;
    ps1::TouchOverlay touch_;

    std::thread worker_;
    std::atomic<LoadState> state_{LoadState::Idle};
    std::atomic<float> progress_{0.0f};
    std::atomic<bool> has_frame_{false};
    std::atomic<bool> paused_{false};
    mutable std::mutex error_mutex_;
    std::string error_;

    mutable std::mutex path_mutex_;
    std::string prepared_path_;
    std::string system_dir_;
    std::string save_dir_;
    std::string pending_import_path_;
    std::string pending_import_path_;
    bool started_ = false;
};

} // namespace hmbtn
