#include "hmbtn_game.hpp"

#include <android/log.h>
#include <sys/stat.h>
#include <cerrno>
#include <cstring>
#include <utility>

#include "hmbtn_asset_installer.hpp"
#include "libretro.h"

#define LOG_TAG "HMBTN_RUNTIME"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace hmbtn {

namespace {

bool ensure_dir(const std::string& path) {
    if (path.empty()) return false;
    std::string current;
    for (size_t i = 0; i < path.size(); ++i) {
        current.push_back(path[i]);
        if (path[i] == '/' || i + 1 == path.size()) {
            if (current == "/") continue;
            if (current.back() == '/') current.pop_back();
            if (current.empty()) continue;
            if (mkdir(current.c_str(), 0770) != 0 && errno != EEXIST) {
                LOGE("mkdir(%s): %s", current.c_str(), std::strerror(errno));
                return false;
            }
        }
    }
    return true;
}

} // namespace

GameRuntime::~GameRuntime() {
    stop();
}

bool GameRuntime::start(AAssetManager* mgr, const std::string& internal_dir) {
    if (started_) return false;
    started_ = true;
    state_.store(LoadState::Preparing, std::memory_order_release);
    progress_.store(0.0f, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(error_mutex_);
        error_.clear();
    }
    worker_ = std::thread(&GameRuntime::worker_main, this, mgr, internal_dir);
    return true;
}

void GameRuntime::stop() {
    if (worker_.joinable()) worker_.join();
    audio_.shutdown();
    core_.unload();
    started_ = false;
    state_.store(LoadState::Idle, std::memory_order_release);
    has_frame_ = false;
}

void GameRuntime::worker_main(AAssetManager* mgr, std::string internal_dir) {
    LOGI("worker: start (internal=%s)", internal_dir.c_str());

    const std::string system_dir = internal_dir + "/system";
    const std::string save_dir = internal_dir + "/saves";
    if (!ensure_dir(system_dir) || !ensure_dir(save_dir)) {
        set_error("Tidak dapat membuat folder data internal");
        return;
    }

    auto install = AssetInstaller::ensure_iso(mgr, internal_dir, &progress_);
    if (!install.ok) {
        set_error(install.error);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(path_mutex_);
        prepared_path_ = install.path;
        system_dir_ = system_dir;
        save_dir_ = save_dir;
    }
    progress_.store(1.0f, std::memory_order_relaxed);
    state_.store(LoadState::Prepared, std::memory_order_release);
    LOGI("worker: ISO ready, waiting for GL thread to load the core");
}

bool GameRuntime::load_core_locked() {
    std::string path;
    std::string system_dir;
    std::string save_dir;
    {
        std::lock_guard<std::mutex> lock(path_mutex_);
        path = prepared_path_;
        system_dir = system_dir_;
        save_dir = save_dir_;
    }
    if (path.empty()) {
        set_error("ISO tidak tersedia");
        return false;
    }

    core_.set_input_callback(&GameRuntime::input_trampoline, this);
    if (!core_.load(path, system_dir, save_dir)) {
        set_error("PCSX-ReARMed gagal memuat HMBTN-Indonesia.iso");
        return false;
    }

    audio_.set_status_callback(&GameRuntime::audio_status_trampoline, this);
    if (!audio_.init(static_cast<int>(core_.av_info().sample_rate))) {
        LOGI("audio init failed, continuing in silence");
    }
    core_.set_audio_callback(
        [](void* user, const int16_t* frames, size_t frame_count) -> size_t {
            auto* self = static_cast<GameRuntime*>(user);
            self->audio_.push(frames, frame_count);
            return frame_count;
        },
        this);
    return true;
}

void GameRuntime::tick() {
    const LoadState current = state_.load(std::memory_order_acquire);
    if (current == LoadState::Prepared) {
        if (!load_core_locked()) return;
        state_.store(LoadState::Running, std::memory_order_release);
        LOGI("core running");
    } else if (current != LoadState::Running) {
        return;
    }

    pad_.set_touch_mask(touch_.pad_mask());
    core_.run();
    if (core_.frame().data) has_frame_ = true;
}

void GameRuntime::set_error(const std::string& message) {
    LOGE("fatal: %s", message.c_str());
    {
        std::lock_guard<std::mutex> lock(error_mutex_);
        error_ = message;
    }
    state_.store(LoadState::Error, std::memory_order_release);
}

std::string GameRuntime::error() const {
    std::lock_guard<std::mutex> lock(error_mutex_);
    return error_;
}

int16_t GameRuntime::input_trampoline(void* user, unsigned port, unsigned device,
                                      unsigned index, unsigned id) {
    (void)index;
    if (port != 0) return 0;
    auto* self = static_cast<GameRuntime*>(user);
    if (device != RETRO_DEVICE_JOYPAD) return 0;

    const uint16_t buttons = self->pad_.read_buttons();
    bool pressed = false;
    switch (id) {
        case RETRO_DEVICE_ID_JOYPAD_UP:     pressed = (buttons & ps1::PAD_UP) == 0; break;
        case RETRO_DEVICE_ID_JOYPAD_DOWN:   pressed = (buttons & ps1::PAD_DOWN) == 0; break;
        case RETRO_DEVICE_ID_JOYPAD_LEFT:   pressed = (buttons & ps1::PAD_LEFT) == 0; break;
        case RETRO_DEVICE_ID_JOYPAD_RIGHT:  pressed = (buttons & ps1::PAD_RIGHT) == 0; break;
        case RETRO_DEVICE_ID_JOYPAD_B:      pressed = (buttons & ps1::PAD_CROSS) == 0; break;
        case RETRO_DEVICE_ID_JOYPAD_A:      pressed = (buttons & ps1::PAD_CIRCLE) == 0; break;
        case RETRO_DEVICE_ID_JOYPAD_X:      pressed = (buttons & ps1::PAD_TRIANGLE) == 0; break;
        case RETRO_DEVICE_ID_JOYPAD_Y:      pressed = (buttons & ps1::PAD_SQUARE) == 0; break;
        case RETRO_DEVICE_ID_JOYPAD_L:      pressed = (buttons & ps1::PAD_L1) == 0; break;
        case RETRO_DEVICE_ID_JOYPAD_L2:     pressed = (buttons & ps1::PAD_L2) == 0; break;
        case RETRO_DEVICE_ID_JOYPAD_R:      pressed = (buttons & ps1::PAD_R1) == 0; break;
        case RETRO_DEVICE_ID_JOYPAD_R2:     pressed = (buttons & ps1::PAD_R2) == 0; break;
        case RETRO_DEVICE_ID_JOYPAD_L3:     pressed = (buttons & ps1::PAD_L3) == 0; break;
        case RETRO_DEVICE_ID_JOYPAD_R3:     pressed = (buttons & ps1::PAD_R3) == 0; break;
        case RETRO_DEVICE_ID_JOYPAD_START:  pressed = (buttons & ps1::PAD_START) == 0; break;
        case RETRO_DEVICE_ID_JOYPAD_SELECT: pressed = (buttons & ps1::PAD_SELECT) == 0; break;
        default: break;
    }
    return pressed ? 1 : 0;
}

void GameRuntime::audio_status_trampoline(void* user, bool active, unsigned occupancy,
                                           bool underrun_likely) {
    auto* self = static_cast<GameRuntime*>(user);
    self->core_.notify_audio_status(active, occupancy, underrun_likely);
}

} // namespace hmbtn
