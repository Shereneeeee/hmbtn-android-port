#include "hmbtn_game.hpp"
#include "ps1_crash_logger.hpp"

#include <android/log.h>
#include <algorithm>
#include <array>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HMBTN", __VA_ARGS__)

namespace hmbtn {

namespace {
constexpr uint32_t kOtHeadAddr = 0x80180000u;
constexpr uint32_t kPacketBufAddr = 0x80181000u;
} // namespace

bool GameRuntime::init(AAssetManager* mgr, int surface_w, int surface_h) {
    diag::log("GameRuntime::init: mem_.reset()");
    mem_.reset();
    gte_.reset();

    diag::log("GameRuntime::init: cdrom_.init(mgr=%p)", mgr);
    if (!cdrom_.init(mgr)) {
        diag::log("GameRuntime::init: ERROR cdrom_.init failed");
        return false;
    }

    diag::log("GameRuntime::init: loader_.load_main_exe(SLUS_011.15)");
    if (!loader_.load_main_exe(cdrom_, mem_, exe_hdr_)) {
        diag::log("GameRuntime::init: ERROR load_main_exe failed");
        return false;
    }
    diag::log("Loaded SLUS_011.15: PC=0x%08X t_addr=0x%08X t_size=0x%X", exe_hdr_.pc, exe_hdr_.t_addr, exe_hdr_.t_size);

    diag::log("GameRuntime::init: loading A_FILE.BIN overlays (chunks 8, 17, 28)");
    const bool ov8 = loader_.load_overlay_chunk(cdrom_, mem_, 8, 0x800B8000u);
    const bool ov17 = loader_.load_overlay_chunk(cdrom_, mem_, 17, 0x800B7E00u);
    const bool ov28 = loader_.load_overlay_chunk(cdrom_, mem_, 28, 0x800B8000u);
    diag::log("GameRuntime::init: overlays loaded (8=%d, 17=%d, 28=%d)", ov8, ov17, ov28);

    diag::log("GameRuntime::init: reading Chunk 16 TIM sprites");
    std::vector<uint8_t> tim_chunk;
    if (cdrom_.read_afile_chunk(16, tim_chunk)) {
        const bool tim_ok = loader_.upload_tim_to_vram(mem_, tim_chunk.data(), tim_chunk.size());
        diag::log("GameRuntime::init: Chunk 16 TIM uploaded (%zu bytes, ok=%d)", tim_chunk.size(), tim_ok);
    } else {
        diag::log("GameRuntime::init: WARNING Chunk 16 TIM read failed");
    }

    diag::log("GameRuntime::init: gpu_.init(%dx%d)", surface_w, surface_h);
    if (!gpu_.init(surface_w, surface_h)) {
        diag::log("GameRuntime::init: ERROR gpu_.init failed");
        return false;
    }
    diag::log("GameRuntime::init: gpu_.sync_vram()");
    gpu_.sync_vram(mem_);

    diag::log("GameRuntime::init: touch_.init()");
    touch_.init();

    diag::log("GameRuntime::init: credit_.init() (splash 0neShot port)");
    const bool credit_ok = credit_.init(mgr);
    diag::log("GameRuntime::init: credit_.init returned %s", credit_ok ? "true" : "false");

    scene_ = SceneState::Splash;
    splash_start_ = std::chrono::steady_clock::now();

    diag::log("GameRuntime::init: spu_.init(mgr)");
    if (spu_.init(mgr)) {
        diag::log("GameRuntime::init: spu_.load_bgm_wav(audio/01.wav)");
        const bool bgm_ok = spu_.load_bgm_wav("audio/01.wav", true);
        diag::log("GameRuntime::init: load_bgm_wav returned %s", bgm_ok ? "true" : "false");
    } else {
        diag::log("GameRuntime::init: WARNING spu_.init failed (continuing without audio)");
    }
    diag::log("GameRuntime::init: COMPLETE");
    return true;
}

void GameRuntime::shutdown() {
    spu_.shutdown();
    credit_.shutdown();
    touch_.shutdown();
    gpu_.shutdown();
}

void GameRuntime::resize(int surface_w, int surface_h) {
    gpu_.resize(surface_w, surface_h);
}

void GameRuntime::build_ordering_table() {
    // Build a PS1 Ordering Table (OT) with GP0 primitives in RAM
    uint32_t pkt_addr = kPacketBufAddr;
    uint32_t prev_tag_addr = 0xFFFFFFu;

    auto append_packet = [&](const std::vector<uint32_t>& words) {
        const uint32_t tag_addr = pkt_addr;
        const uint32_t tag = (static_cast<uint32_t>(words.size()) << 24) | (prev_tag_addr & 0x00FFFFFFu);
        mem_.write32(tag_addr, tag);
        for (size_t i = 0; i < words.size(); ++i) {
            mem_.write32(tag_addr + 4u + static_cast<uint32_t>(i) * 4u, words[i]);
        }
        prev_tag_addr = tag_addr;
        pkt_addr += 4u + static_cast<uint32_t>(words.size()) * 4u;
    };

    // Set Texpage: (320, 0) -> tx=5, ty=0, depth=0 (4bpp), abr=0 (0.5B+0.5F)
    append_packet({0xE1000005u});

    // Semi-transparent UI backdrop quad (0x2A: semi-transparent untextured quad)
    append_packet({
        0x2A305020u,
        (20u << 16) | 20u,
        (20u << 16) | 300u,
        (220u << 16) | 20u,
        (220u << 16) | 300u,
    });

    // Textured 16x16 TIM sprite from VRAM (320, 1) with CLUT (320, 0)
    const uint16_t cx = static_cast<uint16_t>(cursor_x_);
    const uint16_t cy = static_cast<uint16_t>(cursor_y_);
    const uint32_t clut_id = (0u << 6) | (320u / 16u);
    append_packet({
        0x7C808080u,
        (static_cast<uint32_t>(cy) << 16) | cx,
        (clut_id << 16) | (1u << 8) | 0u,
    });

    mem_.write32(kOtHeadAddr, prev_tag_addr & 0x00FFFFFFu);
}

void GameRuntime::tick_frame() {
    ++frame_counter_;
    if (frame_counter_ == 1) {
        diag::log("GameRuntime::tick_frame: rendering frame #1 (Splash)");
    }
    pad_.set_touch_mask(touch_.pad_mask());
    const uint16_t buttons = pad_.read_buttons();

    if (scene_ == SceneState::Splash) {
        const float elapsed = std::chrono::duration<float>(
            std::chrono::steady_clock::now() - splash_start_).count();
        if (elapsed >= 3.0f) {
            scene_ = SceneState::TitleScreen;
        } else {
            float alpha = 1.0f;
            if (elapsed < 0.7f) {
                alpha = elapsed / 0.7f;
            } else if (elapsed > 2.3f) {
                alpha = std::max(0.0f, (3.0f - elapsed) / 0.7f);
            }
            glViewport(0, 0, gpu_.surface_width(), gpu_.surface_height());
            glClearColor(0.04f, 0.05f, 0.07f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            credit_.render_splash(gpu_.surface_width(), gpu_.surface_height(), alpha);
            prev_buttons_ = buttons;
            return;
        }
    }

    if (scene_ == SceneState::TitleScreen) {
        const bool start_pressed = ((buttons & ps1::PAD_START) == 0) && ((prev_buttons_ & ps1::PAD_START) != 0);
        const bool cross_pressed = ((buttons & ps1::PAD_CROSS) == 0) && ((prev_buttons_ & ps1::PAD_CROSS) != 0);
        if (start_pressed || cross_pressed) {
            scene_ = SceneState::InGame;
        }
    }

    const float speed = 2.5f;
    if ((buttons & ps1::PAD_LEFT) == 0)  cursor_x_ -= speed;
    if ((buttons & ps1::PAD_RIGHT) == 0) cursor_x_ += speed;
    if ((buttons & ps1::PAD_UP) == 0)    cursor_y_ -= speed;
    if ((buttons & ps1::PAD_DOWN) == 0)  cursor_y_ += speed;
    cursor_x_ = std::clamp(cursor_x_, 0.0f, 304.0f);
    cursor_y_ = std::clamp(cursor_y_, 0.0f, 224.0f);

    // GTE transform test tick for 3D scene readiness
    gte_.v0 = {static_cast<int16_t>(cursor_x_ - 160), static_cast<int16_t>(cursor_y_ - 120), 256};
    gte_.h = 128;
    gte_.rt = {4096, 0, 0, 0, 4096, 0, 0, 0, 4096};
    gte_.rtps(0, true, false);

    prev_buttons_ = buttons;

    build_ordering_table();
    gpu_.begin_frame();
    gpu_.draw_otag(mem_, mem_.read32(kOtHeadAddr));
    if (scene_ == SceneState::TitleScreen) {
        credit_.render_title_watermark(gpu_.surface_width(), gpu_.surface_height(), 0.85f);
    }
    touch_.render(gpu_.surface_width(), gpu_.surface_height());
}

} // namespace hmbtn
