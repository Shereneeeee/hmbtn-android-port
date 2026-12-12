#pragma once

#include "hmbtn_exe_loader.hpp"
#include "ps1_cdrom_assets.hpp"
#include "ps1_gpu_gles3.hpp"
#include "ps1_gte.hpp"
#include "ps1_memory.hpp"
#include "ps1_pad.hpp"
#include "ps1_spu_aaudio.hpp"
#include "ps1_touch_overlay.hpp"
#include "ps1_credit_overlay.hpp"
#include <android/asset_manager.h>
#include <chrono>
#include <cstdint>

namespace hmbtn {

enum class SceneState {
    Splash,
    TitleScreen,
    InGame,
};

/// Main HLE runtime for Harvest Moon: Back to Nature (Indonesia).
class GameRuntime {
public:
    bool init(AAssetManager* mgr, int surface_w, int surface_h);
    void shutdown();
    void resize(int surface_w, int surface_h);
    void tick_frame();

    ps1::PadState& pad() { return pad_; }
    ps1::TouchOverlay& touch_overlay() { return touch_; }

private:
    ps1::MemoryBus mem_;
    ps1::Gte gte_;
    ps1::GpuGles3 gpu_;
    ps1::SpuAAudio spu_;
    ps1::CdromAssets cdrom_;
    ps1::PadState pad_;
    ps1::TouchOverlay touch_;
    ps1::CreditOverlay credit_;
    ExeLoader loader_;
    PsxExeHeader exe_hdr_;

    SceneState scene_ = SceneState::Splash;
    std::chrono::steady_clock::time_point splash_start_{};
    uint32_t frame_counter_ = 0;
    uint16_t prev_buttons_ = 0xFFFFu;
    float cursor_x_ = 152.0f;
    float cursor_y_ = 112.0f;

    void build_ordering_table();
};

} // namespace hmbtn
