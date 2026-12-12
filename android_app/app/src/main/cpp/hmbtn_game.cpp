#include "hmbtn_game.hpp"

#include <android/log.h>
#include <algorithm>
#include <pthread.h>
#include <sys/stat.h>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fstream>
#include <exception>
#include <utility>

#include "hmbtn_asset_installer.hpp"
#include "libretro.h"
#include "ps1_crash_logger.hpp"

#define LOG_TAG "HMBTN_RUNTIME"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#define RLOGI(...) do { LOGI(__VA_ARGS__); diag::log("runtime: " __VA_ARGS__); } while (0)
#define RLOGE(...) do { LOGE(__VA_ARGS__); diag::log("runtime ERROR: " __VA_ARGS__); } while (0)

namespace hmbtn {

namespace {

using Clock = std::chrono::steady_clock;

double seconds_since(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

bool ensure_dir(const std::string& path) {
    if (path.empty()) return false;
    struct stat st {};
    if (stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) return true;
    std::string current;
    current.reserve(path.size());
    for (size_t i = 0; i < path.size(); ++i) {
        current.push_back(path[i]);
        if (path[i] == '/' || i + 1 == path.size()) {
            if (current == "/") continue;
            if (current.back() == '/') current.pop_back();
            if (current.empty()) continue;
            if (stat(current.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) continue;
            if (mkdir(current.c_str(), 0770) != 0 && errno != EEXIST) {
                if (errno == EACCES || errno == EPERM || errno == EROFS) continue;
                return false;
            }
        }
    }
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

} // namespace

GameRuntime::~GameRuntime() {
    stop();
}

bool GameRuntime::start(AAssetManager* mgr, const std::string& internal_dir) {
    if (started_) return false;
    started_ = true;
    has_frame_ = false;
    state_.store(LoadState::Preparing, std::memory_order_release);
    progress_.store(0.0f, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(error_mutex_);
        error_.clear();
    }
    RLOGI("start: assetManager=%p internal=%s", mgr, internal_dir.c_str());
    worker_ = std::thread(&GameRuntime::worker_main, this, mgr, internal_dir);
    RLOGI("start: worker thread launched, state=Preparing");
    return true;
}

void GameRuntime::stop() {
    RLOGI("stop: requested (state=%d)", static_cast<int>(state_.load()));
    if (worker_.joinable()) {
        worker_.join();
        RLOGI("stop: worker joined");
    }
    audio_.shutdown();
    core_.unload();
    started_ = false;
    state_.store(LoadState::Idle, std::memory_order_release);
    has_frame_ = false;
    RLOGI("stop: complete");
}

void GameRuntime::set_paused(bool paused) {
    const bool prev = paused_.exchange(paused, std::memory_order_acq_rel);
    if (prev == paused) return;
    touch_.clear_all();
    const LoadState st = state_.load(std::memory_order_acquire);
    if (paused) {
        RLOGI("set_paused: true (state=%d)", static_cast<int>(st));
        if (st == LoadState::Running) {
            audio_.shutdown();
        }
    } else {
        RLOGI("set_paused: false (state=%d)", static_cast<int>(st));
        if (st == LoadState::Running) {
            const int rate = static_cast<int>(core_.av_info().sample_rate);
            if (rate > 0) {
                audio_.init(rate);
            }
        }
    }
}

void GameRuntime::worker_main(AAssetManager* mgr, std::string internal_dir) {
    pthread_setname_np(pthread_self(), "hmbtn-iso");
    const Clock::time_point started = Clock::now();
    RLOGI("worker: start (internal=%s)", internal_dir.c_str());

    std::string base_dir = internal_dir;
    std::string system_dir = base_dir + "/system";
    std::string save_dir = base_dir + "/saves";

    try {
        if (!ensure_dir(system_dir) || !ensure_dir(save_dir)) {
            const int first_err = errno;
            RLOGE("worker: internal_dir failed (%s: %s), trying external fallback",
                  base_dir.c_str(), std::strerror(first_err));
            base_dir = "/storage/emulated/0/Android/data/id.ps1port.hmbtn/files";
            system_dir = base_dir + "/system";
            save_dir = base_dir + "/saves";
            if (!ensure_dir(system_dir) || !ensure_dir(save_dir)) {
                set_error(std::string("Gagal folder data: ") + std::strerror(errno));
                return;
            }
        }
        RLOGI("worker: system=%s save=%s", system_dir.c_str(), save_dir.c_str());

        auto install = AssetInstaller::ensure_iso(mgr, base_dir, &progress_);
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
        RLOGI("worker: ISO ready at %s, state=Prepared (copy took %.1fs)",
              install.path.c_str(), seconds_since(started));
    } catch (const std::exception& e) {
        set_error(std::string("Kesalahan penyiapan ISO: ") + e.what());
    } catch (...) {
        set_error("Kesalahan tidak dikenal saat menyiapkan ISO");
    }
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

    const Clock::time_point started = Clock::now();
    RLOGI("load_core: begin path=%s system=%s save=%s", path.c_str(),
          system_dir.c_str(), save_dir.c_str());

    core_.set_input_callback(&GameRuntime::input_trampoline, this);
    RLOGI("load_core: calling Core::load (retro_init + retro_load_game)");
    if (!core_.load(path, system_dir, save_dir)) {
        set_error("PCSX-ReARMed gagal memuat HMBTN-Indonesia.iso");
        return false;
    }
    RLOGI("load_core: core loaded in %.1fs", seconds_since(started));

    const auto& av = core_.av_info();
    RLOGI("load_core: av %ux%u %.3f fps %.0f Hz aspect=%.3f",
          av.base_width, av.base_height, av.fps, av.sample_rate, av.aspect_ratio);

    audio_.set_status_callback(&GameRuntime::audio_status_trampoline, this);
    RLOGI("load_core: initializing AAudio at %d Hz", static_cast<int>(av.sample_rate));
    if (!audio_.init(static_cast<int>(core_.av_info().sample_rate))) {
        RLOGI("load_core: audio init failed, continuing in silence");
    } else {
        RLOGI("load_core: audio ready");
    }
    core_.set_audio_callback(
        [](void* user, const int16_t* frames, size_t frame_count) -> size_t {
            auto* self = static_cast<GameRuntime*>(user);
            self->audio_.push(frames, frame_count);
            return frame_count;
        },
        this);
    RLOGI("load_core: done in %.1fs", seconds_since(started));
    return true;
}

void GameRuntime::tick() {
    if (paused_.load(std::memory_order_acquire)) return;
    const LoadState current = state_.load(std::memory_order_acquire);
    if (current == LoadState::Prepared) {
        if (!load_core_locked()) return;
        state_.store(LoadState::Running, std::memory_order_release);
        RLOGI("tick: state=Running, first retro_run");
    } else if (current != LoadState::Running) {
        return;
    }

    std::string import_path;
    {
        std::lock_guard<std::mutex> lock(path_mutex_);
        if (!pending_import_path_.empty()) {
            import_path.swap(pending_import_path_);
        }
    }
    if (!import_path.empty()) {
        std::string msg;
        core_.import_external_save(import_path, msg);
        touch_.set_toast(msg, 3.2);
    }

    std::string import_path;
    {
        std::lock_guard<std::mutex> lock(path_mutex_);
        if (!pending_import_path_.empty()) {
            import_path.swap(pending_import_path_);
        }
    }
    if (!import_path.empty()) {
        std::string msg;
        core_.import_external_save(import_path, msg);
        touch_.set_toast(msg, 3.2);
    }

    pad_.set_touch_mask(touch_.pad_mask());
    pad_.set_analog_left(touch_.analog_x(), touch_.analog_y());
    core_.run();
    if (core_.frame().data) has_frame_ = true;
}

void GameRuntime::set_error(const std::string& message) {
    RLOGE("fatal: %s", message.c_str());
    {
        std::lock_guard<std::mutex> lock(error_mutex_);
        error_ = message;
    }
    state_.store(LoadState::Error, std::memory_order_release);
    RLOGE("state=Error");
}

std::string GameRuntime::error() const {
    std::lock_guard<std::mutex> lock(error_mutex_);
    return error_;
}

int16_t GameRuntime::input_trampoline(void* user, unsigned port, unsigned device,
                                      unsigned index, unsigned id) {
    if (port != 0) return 0;
    auto* self = static_cast<GameRuntime*>(user);
    if (device == RETRO_DEVICE_ANALOG) {
        if (index == RETRO_DEVICE_INDEX_ANALOG_LEFT) {
            const int raw = (id == RETRO_DEVICE_ID_ANALOG_X)
                ? (static_cast<int>(self->pad_.left_x()) - 128) * 256
                : (id == RETRO_DEVICE_ID_ANALOG_Y)
                    ? (static_cast<int>(self->pad_.left_y()) - 128) * 256
                    : 0;
            return static_cast<int16_t>(std::clamp(raw, -32767, 32767));
        }
        return 0;
    }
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


void GameRuntime::queue_import_save(const std::string& temp_path) {
    std::lock_guard<std::mutex> lock(path_mutex_);
    pending_import_path_ = temp_path;
}

bool GameRuntime::quick_save(std::string& out_msg) {
    std::string sdir;
    {
        std::lock_guard<std::mutex> lock(path_mutex_);
        sdir = save_dir_;
    }
    if (sdir.empty() || !core_.save_state_file(sdir + "/quicksave.state")) {
        out_msg = "GAGAL MENYIMPAN STATE";
        return false;
    }
    out_msg = "QUICK SAVE TERSIMPAN";
    return true;
}

bool GameRuntime::quick_load(std::string& out_msg) {
    std::string sdir;
    {
        std::lock_guard<std::mutex> lock(path_mutex_);
        sdir = save_dir_;
    }
    if (sdir.empty() || !core_.load_state_file(sdir + "/quicksave.state")) {
        out_msg = "BELUM ADA QUICK SAVE";
        return false;
    }
    out_msg = "QUICK SAVE DIMUAT";
    return true;
}

bool GameRuntime::export_saves(const std::string& ext_dir, std::string& out_mc_path, std::string& out_st_path) {
    std::string sdir;
    {
        std::lock_guard<std::mutex> lock(path_mutex_);
        sdir = save_dir_;
    }
    if (sdir.empty() || ext_dir.empty()) return false;
    out_mc_path = ext_dir + "/HMBTN_MemoryCard.srm";
    out_st_path = ext_dir + "/HMBTN_QuickState.state";
    const bool mc_ok = core_.export_memcard_file(out_mc_path);
    // Copy state if exists
    std::ifstream in(sdir + "/quicksave.state", std::ios::binary);
    bool st_ok = false;
    if (in.is_open()) {
        std::ofstream out(out_st_path, std::ios::binary | std::ios::trunc);
        out << in.rdbuf();
        st_ok = out.good();
    }
    if (!st_ok) out_st_path.clear();
    if (!mc_ok) out_mc_path.clear();
    return mc_ok || st_ok;
}

bool GameRuntime::apply_dev_cheat(int cheat_id, std::string& out_msg) {
    return core_.apply_hmbtn_cheat(cheat_id, out_msg);
}

bool GameRuntime::dump_ram(const std::string& ext_dir, std::string& out_ram_path) {
    if (ext_dir.empty()) return false;
    out_ram_path = ext_dir + "/hmbtn_ps1_ram.bin";
    return core_.dump_system_ram(out_ram_path);
}


void GameRuntime::queue_import_save(const std::string& temp_path) {
    std::lock_guard<std::mutex> lock(path_mutex_);
    pending_import_path_ = temp_path;
}

bool GameRuntime::quick_save(std::string& out_msg) {
    std::string sdir;
    {
        std::lock_guard<std::mutex> lock(path_mutex_);
        sdir = save_dir_;
    }
    if (sdir.empty() || !core_.save_state_file(sdir + "/quicksave.state")) {
        out_msg = "GAGAL MENYIMPAN STATE";
        return false;
    }
    out_msg = "QUICK SAVE TERSIMPAN";
    return true;
}

bool GameRuntime::quick_load(std::string& out_msg) {
    std::string sdir;
    {
        std::lock_guard<std::mutex> lock(path_mutex_);
        sdir = save_dir_;
    }
    if (sdir.empty() || !core_.load_state_file(sdir + "/quicksave.state")) {
        out_msg = "BELUM ADA QUICK SAVE";
        return false;
    }
    out_msg = "QUICK SAVE DIMUAT";
    return true;
}

bool GameRuntime::export_saves(const std::string& ext_dir, std::string& out_mc_path, std::string& out_st_path) {
    std::string sdir;
    {
        std::lock_guard<std::mutex> lock(path_mutex_);
        sdir = save_dir_;
    }
    if (sdir.empty() || ext_dir.empty()) return false;
    out_mc_path = ext_dir + "/HMBTN_MemoryCard.srm";
    out_st_path = ext_dir + "/HMBTN_QuickState.state";
    const bool mc_ok = core_.export_memcard_file(out_mc_path);
    // Copy state if exists
    std::ifstream in(sdir + "/quicksave.state", std::ios::binary);
    bool st_ok = false;
    if (in.is_open()) {
        std::ofstream out(out_st_path, std::ios::binary | std::ios::trunc);
        out << in.rdbuf();
        st_ok = out.good();
    }
    if (!st_ok) out_st_path.clear();
    if (!mc_ok) out_mc_path.clear();
    return mc_ok || st_ok;
}

bool GameRuntime::apply_dev_cheat(int cheat_id, std::string& out_msg) {
    return core_.apply_hmbtn_cheat(cheat_id, out_msg);
}

bool GameRuntime::dump_ram(const std::string& ext_dir, std::string& out_ram_path) {
    if (ext_dir.empty()) return false;
    out_ram_path = ext_dir + "/hmbtn_ps1_ram.bin";
    return core_.dump_system_ram(out_ram_path);
}

} // namespace hmbtn
