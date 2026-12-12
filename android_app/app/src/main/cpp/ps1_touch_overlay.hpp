#pragma once

#include "ps1_pad.hpp"
#include <GLES3/gl3.h>
#include <array>
#include <cstdint>

namespace ps1 {

struct TouchButtonRect {
    PadButton btn;
    float cx, cy, radius; // normalized 0..1 screen coords (cx, cy) and radius in Y-fraction
    bool pressed = false;
};

/// Transparent on-screen virtual PlayStation controller (D-Pad, Face, L1/L2, R1/R2, Start, Select).
class TouchOverlay {
public:
    bool init();
    void shutdown();

    void handle_pointer_down(int pointer_id, float norm_x, float norm_y);
    void handle_pointer_move(int pointer_id, float norm_x, float norm_y);
    void handle_pointer_up(int pointer_id);
    void clear_all();

    [[nodiscard]] uint16_t pad_mask() const;
    void render(int surface_w, int surface_h);

private:
    struct PointerState {
        int id = -1;
        float x = 0.0f;
        float y = 0.0f;
    };

    std::array<TouchButtonRect, 14> buttons_{};
    std::array<PointerState, 8> pointers_{};

    GLuint program_ = 0;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    GLint u_res_loc_ = -1;

    void recompute_pressed();
};

} // namespace ps1
