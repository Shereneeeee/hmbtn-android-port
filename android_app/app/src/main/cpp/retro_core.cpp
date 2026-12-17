#include "retro_core.hpp"

#include <android/log.h>
#include <dlfcn.h>
#include <sys/stat.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>
#include <utility>

#include "libretro.h"
#include "ps1_crash_logger.hpp"

#define LOG_TAG "HMBTN_CORE"
#define LOGI(...) do { __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__); \
                       diag::log("core: " __VA_ARGS__); } while (0)
#define LOGW(...) do { __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__); \
                       diag::log("core WARN: " __VA_ARGS__); } while (0)
#define LOGE(...) do { __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__); \
                       diag::log("core ERROR: " __VA_ARGS__); } while (0)

// PCSX-ReARMed defines this only in its own source tree; it is not part of the
// public libretro header shipped in deps/libretro-common.
#ifndef RETRO_ENVIRONMENT_SET_SAVE_STATE_DISABLE_UNDO
#define RETRO_ENVIRONMENT_SET_SAVE_STATE_DISABLE_UNDO 0x800005
#endif

namespace retro {

Core* Core::instance_ = nullptr;

namespace {

struct DefaultVariable {
    const char* key;
    const char* value;
};

// Values that make the core behave like a fixed, single-disc handheld:
// HLE BIOS (no external BIOS file needed), no menu, memory card on the
// save directory, and a small amount of automatic frameskip so audio does
// not crackle on slower phones.
const DefaultVariable kDefaultVariables[] = {
    {"pcsx_rearmed_bios", "HLE"},
    {"pcsx_rearmed_region", "auto"},
    {"pcsx_rearmed_memcard1", "libretro"},
    {"pcsx_rearmed_memcard2", "none"},
    // Keep every rendered frame: this is a 2D title and the device is fast
    // enough; audio underruns are handled by the AAudio ring buffer instead.
    {"pcsx_rearmed_frameskip_type", "disabled"},
    {"pcsx_rearmed_frameskip_threshold", "45"},
    {"pcsx_rearmed_frameskip_interval", "3"},
    {"pcsx_rearmed_display_info", "disabled"},
    {"pcsx_rearmed_show_bios_bootlogo", "disabled"},
    {"pcsx_rearmed_rgb32_output", "disabled"},
    {"pcsx_rearmed_scale_hires", "enabled"},
    {"pcsx_rearmed_fractional_framerate", "auto"},
    {"pcsx_rearmed_alt_flip", "auto"},
    {"pcsx_rearmed_spu_thread", "disabled"},
    {"pcsx_rearmed_spu_reverb", "enabled"},
    {"pcsx_rearmed_spu_interpolation", "gaussian"},
    {"pcsx_rearmed_drc", "enabled"},
    {"pcsx_rearmed_cd_turbo", "disabled"},
    {"pcsx_rearmed_cd_readahead", "64"},
    {"pcsx_rearmed_psxclock", "auto"},
    {"pcsx_rearmed_analog_combo", "disabled"},
    {"pcsx_rearmed_dithering", "enabled"},
    {"pcsx_rearmed_gpu_slow_llists", "auto"},
    {"pcsx_rearmed_neon_interlace_enable_v2", "auto"},
    {"pcsx_rearmed_neon_enhancement_enable", "disabled"},
    {"pcsx_rearmed_screen_centering", "auto"},
    {"pcsx_rearmed_show_overscan", "disabled"},
    {"pcsx_rearmed_noxadecoding", "disabled"},
    {"pcsx_rearmed_nocdaudio", "disabled"},
    {"pcsx_rearmed_gpu_thread_rendering", "disabled"},
};

bool lookup_default_variable(const char* key, const char** value) {
    if (!key) return false;
    for (const auto& entry : kDefaultVariables) {
        if (std::strcmp(entry.key, key) == 0) {
            *value = entry.value;
            return true;
        }
    }
    return false;
}

int android_priority(enum retro_log_level level) {
    switch (level) {
        case RETRO_LOG_DEBUG: return ANDROID_LOG_DEBUG;
        case RETRO_LOG_INFO: return ANDROID_LOG_INFO;
        case RETRO_LOG_WARN: return ANDROID_LOG_WARN;
        case RETRO_LOG_ERROR: return ANDROID_LOG_ERROR;
        default: return ANDROID_LOG_DEFAULT;
    }
}

} // namespace

Core::~Core() {
    unload();
}

bool Core::load(const std::string& rom_path, const std::string& system_dir,
                const std::string& save_dir) {
    unload();

    system_dir_ = system_dir;
    save_dir_ = save_dir;
    frame_ = {};
    frame_seen_ = false;
    instance_ = this;

    LOGI("load: begin rom=%s system=%s save=%s", rom_path.c_str(),
         system_dir.c_str(), save_dir.c_str());

    Dl_info dli{};
    if (dladdr(reinterpret_cast<void*>(&retro_init), &dli) != 0 && dli.dli_fname) {
        LOGI("load: libretro.so mapped from %s", dli.dli_fname);
    } else {
        LOGW("load: dladdr(retro_init) failed");
    }
    void* self = dlopen("libretro.so", RTLD_NOW | RTLD_NOLOAD);
    if (self) {
        void* load_sym = dlsym(self, "retro_load_game");
        void* run_sym = dlsym(self, "retro_run");
        LOGI("load: dlopen(\"libretro.so\", RTLD_NOLOAD) OK (%p), retro_load_game=%p retro_run=%p",
             self, load_sym, run_sym);
        dlclose(self);
    } else {
        const char* err = dlerror();
        LOGE("load: libretro.so not loaded by name (%s)", err ? err : "unknown");
    }

    LOGI("load: retro_set_environment + retro_init");
    retro_set_environment(&Core::env_trampoline);
    retro_init();

    retro_system_info sys{};
    retro_get_system_info(&sys);
    LOGI("load: core %s %s (api %u, need_fullpath=%d)",
         sys.library_name ? sys.library_name : "?",
         sys.library_version ? sys.library_version : "?", retro_api_version(),
         sys.need_fullpath ? 1 : 0);

    retro_set_video_refresh(&Core::video_trampoline);
    retro_set_audio_sample(&Core::audio_sample_trampoline);
    retro_set_audio_sample_batch(&Core::audio_batch_trampoline);
    retro_set_input_poll(&Core::input_poll_trampoline);
    retro_set_input_state(&Core::input_state_trampoline);

    retro_game_info info{};
    info.path = rom_path.c_str();
    info.data = nullptr;
    info.size = 0;
    info.meta = nullptr;

    LOGI("load: retro_load_game(%s)", rom_path.c_str());
    if (!retro_load_game(&info)) {
        LOGE("load: retro_load_game FAILED");
        retro_deinit();
        initialized_ = false;
        instance_ = nullptr;
        return false;
    }
    LOGI("load: retro_load_game OK");
    loaded_ = true;
    initialized_ = true;
    ensure_memcard_formatted();

    retro_system_av_info av{};
    retro_get_system_av_info(&av);
    update_av_info(av);
    LOGI("load: %.2f fps, %.0f Hz, %ux%u (aspect %.3f)", av_info_.fps,
         av_info_.sample_rate, av_info_.base_width, av_info_.base_height,
         av_info_.aspect_ratio);
    return true;
}


namespace {

uint64_t fnv1a_64(const uint8_t* data, size_t len) {
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < len; ++i) {
        h ^= static_cast<uint64_t>(data[i]);
        h *= 1099511628211ULL;
    }
    return h;
}

void format_ps1_memcard_128k(uint8_t* mc, bool preserve_existing) {
    // Frame 0: Header standar PS1 Memory Card ("MC")
    std::memset(mc, 0x00, 0x80u);
    mc[0] = 'M';
    mc[1] = 'C';
    mc[0x7F] = 0x0E;

    // Frame 1..15: Directory entries (15 blok @ 8KB)
    for (int b = 1; b <= 15; ++b) {
        uint8_t* dir = mc + static_cast<size_t>(b) * 0x80u;
        const bool valid_used = preserve_existing &&
            (dir[0] == 0x51u || dir[0] == 0x52u || dir[0] == 0x53u);
        if (valid_used) {
            uint8_t xsum = 0;
            for (size_t i = 0; i < 0x7Fu; ++i) xsum ^= dir[i];
            dir[0x7F] = xsum;
        } else {
            std::memset(dir, 0x00, 0x80u);
            dir[0] = 0xA0u;
            dir[8] = 0xFFu;
            dir[9] = 0xFFu;
            dir[0x7F] = 0xA0u;
        }
    }

    // Frame 16..35: Broken sector list (standar kartu terformat kosong)
    for (int f = 16; f < 36; ++f) {
        uint8_t* sec = mc + static_cast<size_t>(f) * 0x80u;
        std::memset(sec, 0x00, 0x80u);
        sec[0] = 0xFFu; sec[1] = 0xFFu; sec[2] = 0xFFu; sec[3] = 0xFFu;
        sec[8] = 0xFFu; sec[9] = 0xFFu;
    }
}

} // namespace

void Core::ensure_memcard_formatted() {
    if (!loaded_) return;
    auto* mem = static_cast<uint8_t*>(retro_get_memory_data(RETRO_MEMORY_SAVE_RAM));
    const size_t sz = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    if (!mem || sz < 131072u) return;

    // Coba muat dari .srm atau fallback .mcd yang valid (>= 128 KB)
    const char* candidates[] = {"/HMBTN-Indonesia.srm", "/pcsx-card1.mcd", "/card1.mcd"};
    bool loaded_from_disk = false;
    for (const char* rel : candidates) {
        std::ifstream in(save_dir_ + rel, std::ios::binary | std::ios::ate);
        if (in.is_open() && in.tellg() >= 131072) {
            in.seekg(0, std::ios::beg);
            in.read(reinterpret_cast<char*>(mem), 131072);
            if (in.gcount() == 131072 && mem[0] == 'M' && mem[1] == 'C' && mem[0x7F] == 0x0E) {
                loaded_from_disk = true;
                LOGI("ensure_memcard_formatted: loaded valid MC1 from %s", rel);
                break;
            }
        }
    }

    if (!loaded_from_disk && (mem[0] != 'M' || mem[1] != 'C' || mem[0x7F] != 0x0E)) {
        format_ps1_memcard_128k(mem, false);
        LOGI("ensure_memcard_formatted: initialized fresh formatted PS1 Memory Card 1");
    }
    sync_memcard_to_disk(true);
}

void Core::sync_memcard_to_disk(bool force) {
    if (!loaded_ || save_dir_.empty()) return;
    const auto* mem = static_cast<const uint8_t*>(retro_get_memory_data(RETRO_MEMORY_SAVE_RAM));
    const size_t sz = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    if (!mem || sz < 131072u) return;

    const uint64_t h = fnv1a_64(mem, 131072u);
    if (!force && h == last_mc_hash_) return;
    last_mc_hash_ = h;

    const char* targets[] = {"/HMBTN-Indonesia.srm", "/pcsx-card1.mcd", "/card1.mcd"};
    for (const char* rel : targets) {
        const std::string dst = save_dir_ + rel;
        const std::string tmp = dst + ".tmp";
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (out.is_open()) {
            out.write(reinterpret_cast<const char*>(mem), 131072);
            out.flush();
            const bool ok = out.good();
            out.close();
            if (ok) std::rename(tmp.c_str(), dst.c_str());
        }
    }
}

bool Core::repair_memcard(std::string& out_status) {
    if (!loaded_) {
        out_status = "CORE BELUM AKTIF";
        return false;
    }
    auto* mem = static_cast<uint8_t*>(retro_get_memory_data(RETRO_MEMORY_SAVE_RAM));
    const size_t sz = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    if (!mem || sz < 131072u) {
        out_status = "MEMORY CARD TIDAK TERSEDIA";
        return false;
    }
    format_ps1_memcard_128k(mem, true);
    sync_memcard_to_disk(true);
    out_status = "MC1 TERFORMAT & SIAP SAVE!";
    return true;
}

bool Core::reset_core() {
    if (!loaded_) return false;
    retro_reset();
    return true;
}

bool Core::save_state_file(const std::string& path) {
    if (!loaded_) return false;
    sync_memcard_to_disk(true);
    const size_t sz = retro_serialize_size();
    if (sz == 0) return false;
    std::vector<uint8_t> buf(sz);
    if (!retro_serialize(buf.data(), sz)) return false;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    out.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
    return out.good();
}

bool Core::load_state_file(const std::string& path) {
    if (!loaded_) return false;
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in.is_open()) return false;
    const std::streamsize len = in.tellg();
    if (len <= 0) return false;
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<size_t>(len));
    if (!in.read(reinterpret_cast<char*>(buf.data()), len)) return false;
    const bool ok = retro_unserialize(buf.data(), buf.size());
    if (ok) ensure_memcard_formatted();
    return ok;
}

bool Core::export_memcard_file(const std::string& path) {
    if (!loaded_) return false;
    sync_memcard_to_disk(true);
    void* mem = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    const size_t sz = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    if (mem && sz > 0) {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;
        out.write(static_cast<const char*>(mem), static_cast<std::streamsize>(sz));
        return out.good();
    }
    return false;
}

bool Core::import_external_save(const std::string& src_path, std::string& out_status,
                                bool& out_needs_auto_continue) {
    out_needs_auto_continue = false;
    if (src_path.rfind("ERR:", 0) == 0) {
        out_status = src_path.substr(4);
        return false;
    }
    if (!loaded_) {
        out_status = "GAME BELUM SIAP";
        return false;
    }
    std::ifstream in(src_path, std::ios::binary | std::ios::ate);
    if (!in.is_open()) {
        out_status = "GAGAL MEMBACA FILE SAVE";
        return false;
    }
    const std::streamsize len = in.tellg();
    if (len <= 0) {
        out_status = "FILE SAVE KOSONG";
        return false;
    }
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<size_t>(len));
    if (!in.read(reinterpret_cast<char*>(buf.data()), len)) {
        out_status = "ERROR BACA DATA SAVE";
        return false;
    }

    auto normalize_mc_region = [](uint8_t* mc_128k) -> int {
        int active_blocks = 0;
        for (int b = 1; b <= 15; ++b) {
            uint8_t* dir = mc_128k + static_cast<size_t>(b) * 0x80u;
            if (dir[0] == 0x51u) {
                active_blocks++;
                if (std::memcmp(dir + 0x0Au, "BASLUS-01115", 12) != 0) {
                    std::memcpy(dir + 0x0Au, "BASLUS-01115", 12);
                    if (dir[0x16u] == 0) {
                        dir[0x16u] = '0';
                        dir[0x17u] = '0';
                    }
                }
                uint8_t xsum = 0;
                for (size_t i = 0; i < 0x7Fu; ++i) xsum ^= dir[i];
                dir[0x7Fu] = xsum;
            }
        }
        return active_blocks;
    };

    auto apply_memcard_and_reboot = [&](const uint8_t* raw_mc_128k) -> int {
        std::vector<uint8_t> mc(raw_mc_128k, raw_mc_128k + 131072u);
        const int blocks = normalize_mc_region(mc.data());
        format_ps1_memcard_128k(mc.data(), true);

        void* mem = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
        const size_t sz = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
        if (mem && sz >= 131072u) {
            std::memcpy(mem, mc.data(), 131072u);
        }
        sync_memcard_to_disk(true);
        retro_reset();
        mem = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
        if (mem && sz >= 131072u) {
            std::memcpy(mem, mc.data(), 131072u);
        }
        return blocks;
    };

    auto inject_single_block_to_mc = [&](const uint8_t* dir_128, const uint8_t* block_8k) -> int {
        std::vector<uint8_t> mc(131072u, 0x00u);
        format_ps1_memcard_128k(mc.data(), false);
        if (dir_128) {
            std::memcpy(mc.data() + 0x0080u, dir_128, 128u);
        } else {
            const char* prod = "BASLUS-0111500";
            std::memcpy(mc.data() + 0x008Au, prod, std::strlen(prod));
        }
        mc[0x0080u] = 0x51u;
        mc[0x0084u] = 0x00u; mc[0x0085u] = 0x20u; mc[0x0086u] = 0x00u; mc[0x0087u] = 0x00u;
        mc[0x0088u] = 0xFFu; mc[0x0089u] = 0xFFu;
        std::memcpy(mc.data() + 0x2000u, block_8k, 8192u);
        return apply_memcard_and_reboot(mc.data());
    };

    if (buf.size() >= 131072u && buf.size() <= 140000u) {
        const size_t offset = buf.size() - 131072u;
        const int blocks = apply_memcard_and_reboot(buf.data() + offset);
        if (blocks == 0) {
            out_needs_auto_continue = false;
            out_status = "MEMORY CARD KOSONG (0 SLOT)";
            return false;
        }
        out_needs_auto_continue = true;
        out_status = "MEMUAT DIARY KE GAME...";
        return true;
    }

    if (buf.size() >= 8320u && buf.size() <= 9216u &&
        buf[128] == 'S' && buf[129] == 'C') {
        inject_single_block_to_mc(buf.data(), buf.data() + 128u);
        out_needs_auto_continue = true;
        out_status = "MEMUAT DIARY KE GAME...";
        return true;
    }
    if (buf.size() >= 8192u && buf.size() <= 16384u) {
        for (size_t off = 0; off + 8192u <= buf.size(); ++off) {
            if (buf[off] == 'S' && buf[off + 1] == 'C') {
                const uint8_t* dir = (off >= 128u) ? (buf.data() + off - 128u) : nullptr;
                inject_single_block_to_mc(dir, buf.data() + off);
                out_needs_auto_continue = true;
                out_status = "MEMUAT DIARY KE GAME...";
                return true;
            }
        }
    }

    if (retro_unserialize(buf.data(), buf.size())) {
        std::ofstream out(save_dir_ + "/quicksave.state", std::ios::binary | std::ios::trunc);
        if (out.is_open()) {
            out.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
        }
        out_needs_auto_continue = false;
        out_status = "SAVE STATE LANGSUNG DIMUAT!";
        return true;
    }

    char err_buf[64];
    std::snprintf(err_buf, sizeof(err_buf), "FORMAT TIDAK COCOK (%zu B)", buf.size());
    out_status = err_buf;
    return false;
}

bool Core::apply_hmbtn_cheat(int cheat_id, std::string& out_status) {
    if (!loaded_) {
        out_status = "CORE BELUM AKTIF";
        return false;
    }
    auto* ram = static_cast<uint8_t*>(retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM));
    const size_t ram_sz = retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM);
    if (!ram || ram_sz < 0x100000u) {
        out_status = "RAM PS1 TIDAK TERSEDIA";
        return false;
    }
    auto write16 = [&](size_t off, uint16_t val) {
        if (off + 1 < ram_sz) {
            ram[off] = static_cast<uint8_t>(val & 0xFFu);
            ram[off + 1] = static_cast<uint8_t>((val >> 8) & 0xFFu);
        }
    };

    if (cheat_id == 1) {
        write16(0x071A5C, 0x967F);
        write16(0x071A5E, 0x0098);
        out_status = "DEV: GOLD 9.999.999 G AKTIF";
        return true;
    } else if (cheat_id == 2) {
        write16(0x071A12, 0x03E7);
        ram[0x071A14] = 0x0Au;
        write16(0x071A16, 0x0000);
        out_status = "DEV: STAMINA PENUH + 10 BERRY";
        return true;
    } else if (cheat_id == 3) {
        write16(0x070D38, 0x03E7);
        out_status = "DEV: KAYU BANGUNAN 999 AKTIF";
        return true;
    } else if (cheat_id == 4) {
        write16(0x071A20, 0xFFFF);
        write16(0x071A22, 0xFFFF);
        write16(0x071A24, 0xFFFF);
        write16(0x071A26, 0xFFFF);
        write16(0x071A28, 0xFFFF);
        out_status = "DEV: EXP SEMUA ALAT 400%";
        return true;
    } else if (cheat_id == 5) {
        ram[0x070D02] = 0x00u;
        out_status = "DEV: CUACA BESOK CERAH";
        return true;
    } else if (cheat_id == 6) {
        write16(0x0786B4, 0xFFFF);
        write16(0x078A98, 0xFFFF);
        write16(0x0767A0, 0xFFFF);
        write16(0x076EC0, 0xFFFF);
        write16(0x0772A4, 0xFFFF);
        out_status = "DEV: MAX HATI SEMUA GADIS";
        return true;
    } else if (cheat_id == 7) {
        ram[0x070CF8] = 0x08u;
        ram[0x070CFA] = 0x00u;
        return true;
    }
    out_status = "CHEAT TIDAK DIKENAL";
    return false;
}

bool Core::dump_system_ram(const std::string& dest_path) {
    if (!loaded_) return false;
    const void* ram = retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM);
    const size_t ram_sz = retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM);
    if (!ram || ram_sz == 0) return false;
    std::ofstream out(dest_path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    out.write(static_cast<const char*>(ram), static_cast<std::streamsize>(ram_sz));
    return out.good();
}

void Core::run() {
    if (!loaded_) return;
    retro_run();
    if (++mc_sync_counter_ >= 60u) {
        mc_sync_counter_ = 0;
        sync_memcard_to_disk(false);
    }
}

void Core::unload() {
    if (loaded_) {
        LOGI("retro_unload_game");
        retro_unload_game();
        loaded_ = false;
    }
    if (initialized_) {
        LOGI("retro_deinit");
        retro_deinit();
        initialized_ = false;
    }
    if (instance_ == this) instance_ = nullptr;
}

bool Core::environment(unsigned cmd, void* data) {
    switch (cmd) {
        case RETRO_ENVIRONMENT_GET_CAN_DUPE:
            if (data) *static_cast<bool*>(data) = true;
            return true;

        case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
            if (!data) return false;
            const auto fmt = *static_cast<const enum retro_pixel_format*>(data);
            LOGI("env: SET_PIXEL_FORMAT request=%d (RGB565=%d)", static_cast<int>(fmt),
                 static_cast<int>(RETRO_PIXEL_FORMAT_RGB565));
            return fmt == RETRO_PIXEL_FORMAT_RGB565;
        }

        case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
            // Legacy (v0) variables are enough; PCSX will use SET_VARIABLES.
            if (data) *static_cast<unsigned*>(data) = 0;
            return true;

        case RETRO_ENVIRONMENT_SET_SAVE_STATE_DISABLE_UNDO:
            return true;

        case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
            if (data) *static_cast<const char**>(data) = system_dir_.c_str();
            return true;

        case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
            if (data) *static_cast<const char**>(data) = save_dir_.c_str();
            return true;

        case RETRO_ENVIRONMENT_GET_VARIABLE: {
            auto* var = static_cast<retro_variable*>(data);
            if (!var) return false;
            var->value = nullptr;
            const char* value = nullptr;
            if (lookup_default_variable(var->key, &value)) {
                var->value = value;
                return true;
            }
            return false;
        }

        case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
            if (data) *static_cast<bool*>(data) = false;
            return true;

        case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
            if (data) {
                static_cast<retro_log_callback*>(data)->log = &Core::log_trampoline;
                return true;
            }
            return false;

        case RETRO_ENVIRONMENT_SET_GEOMETRY: {
            if (!data) return false;
            const auto* geom = static_cast<const retro_game_geometry*>(data);
            av_info_.base_width = geom->base_width;
            av_info_.base_height = geom->base_height;
            if (geom->aspect_ratio > 0.0f) av_info_.aspect_ratio = geom->aspect_ratio;
            return true;
        }

        case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
            if (data) update_av_info(*static_cast<const retro_system_av_info*>(data));
            return true;

        case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
        case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
        case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
        case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL:
        case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
        case RETRO_ENVIRONMENT_SET_VARIABLES:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_UPDATE_DISPLAY_CALLBACK:
        case RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE:
        case RETRO_ENVIRONMENT_SET_DISK_CONTROL_EXT_INTERFACE:
        case RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY:
            return true;

        case RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK:
            if (data) {
                const auto* cb = static_cast<const retro_audio_buffer_status_callback*>(data);
                audio_status_callback_ = cb->callback;
            } else {
                audio_status_callback_ = nullptr;
            }
            return true;

        case RETRO_ENVIRONMENT_SET_MESSAGE:
            if (data) {
                const auto* msg = static_cast<const retro_message*>(data);
                if (msg && msg->msg) LOGI("core message: %s", msg->msg);
            }
            return true;

        case RETRO_ENVIRONMENT_SET_MESSAGE_EXT:
            if (data) {
                const auto* msg = static_cast<const retro_message_ext*>(data);
                if (msg && msg->msg) LOGI("core message: %s", msg->msg);
            }
            return true;

        case RETRO_ENVIRONMENT_GET_MESSAGE_INTERFACE_VERSION:
            if (data) *static_cast<unsigned*>(data) = 0;
            return true;

        case RETRO_ENVIRONMENT_GET_INPUT_MAX_USERS:
            if (data) *static_cast<unsigned*>(data) = 1;
            return true;

        case RETRO_ENVIRONMENT_GET_CURRENT_SOFTWARE_FRAMEBUFFER:
        case RETRO_ENVIRONMENT_GET_VFS_INTERFACE:
        case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
        case RETRO_ENVIRONMENT_GET_RUMBLE_INTERFACE:
        case RETRO_ENVIRONMENT_GET_DISK_CONTROL_INTERFACE_VERSION:
            return false;

        default: {
            // Warn once per command: some cores poll an unsupported command
            // every frame and the crash log fsyncs on every write.
            static bool warned[256] = {};
            const unsigned key = cmd & 0xffu;
            if (!warned[key]) {
                warned[key] = true;
                LOGW("env: unhandled command 0x%x", cmd);
            }
            return false;
        }
    }
}

void Core::update_av_info(const retro_system_av_info& info) {
    if (info.timing.fps > 1.0) av_info_.fps = info.timing.fps;
    if (info.timing.sample_rate > 1.0) av_info_.sample_rate = info.timing.sample_rate;
    if (info.geometry.base_width > 0) av_info_.base_width = info.geometry.base_width;
    if (info.geometry.base_height > 0) av_info_.base_height = info.geometry.base_height;
    if (info.geometry.aspect_ratio > 0.0f) av_info_.aspect_ratio = info.geometry.aspect_ratio;
}

bool Core::env_trampoline(unsigned cmd, void* data) {
    return instance_ ? instance_->environment(cmd, data) : false;
}

void Core::video_trampoline(const void* data, unsigned width, unsigned height, size_t pitch) {
    if (!instance_) return;
    if (data) {
        instance_->frame_.data = data;
        instance_->frame_.width = width;
        instance_->frame_.height = height;
        instance_->frame_.pitch = pitch;
        if (!instance_->frame_seen_) {
            LOGI("video: first frame %ux%u pitch=%zu", width, height, pitch);
        }
        instance_->frame_seen_ = true;
    }
    if (instance_->video_callback_ && instance_->frame_seen_) {
        instance_->video_callback_(instance_->video_user_, instance_->frame_);
    }
}

void Core::audio_sample_trampoline(int16_t left, int16_t right) {
    (void)left;
    (void)right;
}

size_t Core::audio_batch_trampoline(const int16_t* data, size_t frames) {
    if (!instance_ || !data) return frames;
    if (instance_->audio_callback_) {
        return instance_->audio_callback_(instance_->audio_user_, data, frames);
    }
    return frames;
}

void Core::input_poll_trampoline() {
}

int16_t Core::input_state_trampoline(unsigned port, unsigned device, unsigned index,
                                      unsigned id) {
    if (!instance_ || !instance_->input_callback_) return 0;
    return instance_->input_callback_(instance_->input_user_, port, device, index, id);
}

void Core::log_trampoline(enum retro_log_level level, const char* fmt, ...) {
    if (!fmt) return;
    va_list ap;
    va_start(ap, fmt);
    __android_log_vprint(android_priority(level), LOG_TAG, fmt, ap);
    va_end(ap);

    // Mirror warnings/errors into the on-device crash log so a failure can be
    // diagnosed without adb/logcat. Per-frame chatter stays out of the file.
    if (level >= RETRO_LOG_WARN) {
        char buffer[512];
        va_start(ap, fmt);
        std::vsnprintf(buffer, sizeof(buffer), fmt, ap);
        va_end(ap);
        diag::log("core[%s]: %s", level == RETRO_LOG_ERROR ? "error" : "warn", buffer);
    }
}

} // namespace retro
