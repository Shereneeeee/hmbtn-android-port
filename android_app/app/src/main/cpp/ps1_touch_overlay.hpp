#pragma once

#include "ps1_pad.hpp"
#include <GLES3/gl3.h>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ps1 {

enum class TouchIcon {
    Up,
    Down,
    Left,
    Right,
    Triangle,
    Circle,
    Cross,
    Square,
    L1,
    L2,
    R1,
    R2,
    Start,
    Select,
};

struct TouchButtonRect {
    PadButton btn = PAD_START;
    float cx = 0.0f; // center X, normalized to surface width
    float cy = 0.0f; // center Y, normalized to surface height
    float rx = 0.0f; // half width in surface-height units
    float ry = 0.0f; // half height in surface-height units
    TouchIcon icon = TouchIcon::Start;
    bool pressed = false;
};

/// Virtual PlayStation controller with vector-drawn PS1 glyphs.
///
/// Geometry is laid out in height-normalized units and converted to pixels at
/// render/hit-test time, so buttons stay circular on any landscape aspect.
class TouchOverlay {
public:
    bool init();
    void shutdown();

    void set_viewport(int surface_w, int surface_h);
    void handle_pointer_down(int pointer_id, float norm_x, float norm_y);
    void handle_pointer_move(int pointer_id, float norm_x, float norm_y);
    void handle_pointer_up(int pointer_id);
    void clear_all();

    [[nodiscard]] uint16_t pad_mask() const;
    void render(int surface_w, int surface_h);

    /// Draws a centered status line (uppercase, bitmap font). Used for the ISO
    /// preparation / core loading messages above the splash progress bar.
    void render_status_line(int surface_w, int surface_h, const std::string& text,
                            float center_y_frac, float alpha);

    /// Draws a wrapped, boxed message (uppercase, bitmap font) for fatal errors.
    void render_message(int surface_w, int surface_h, const std::string& text,
                        float alpha);

private:
    struct PointerState {
        int id = -1;
        float x = 0.0f;
        float y = 0.0f;
    };

    static constexpr size_t kButtonCount = 14;
    std::array<TouchButtonRect, kButtonCount> buttons_{};
    std::array<PointerState, 10> pointers_{};
    float aspect_ = 16.0f / 9.0f;

    GLuint program_ = 0;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    GLint u_res_loc_ = -1;
    std::vector<float> vertices_;

    void recompute_pressed();
    [[nodiscard]] bool hit_test(const TouchButtonRect& button, float norm_x,
                                float norm_y) const;

    void add_vertex(float x, float y, float r, float g, float b, float a);
    void add_quad(float x0, float y0, float x1, float y1, float r, float g, float b,
                  float a);
    void add_triangle(float x0, float y0, float x1, float y1, float x2, float y2,
                      float r, float g, float b, float a);
    void add_line(float x0, float y0, float x1, float y1, float thickness, float r,
                  float g, float b, float a);
    void add_rect_outline(float x0, float y0, float x1, float y1, float thickness,
                          float r, float g, float b, float a);
    void add_circle(float cx, float cy, float radius, int segments, float r, float g,
                    float b, float a);
    void add_ring(float cx, float cy, float radius, float thickness, int segments,
                  float r, float g, float b, float a);
    void add_text(float cx, float cy, float pixel, const char* text, float r, float g,
                  float b, float a);

    void draw_button(const TouchButtonRect& button, int surface_w, int surface_h,
                     float px_per_height);
    void draw_vertices(int surface_w, int surface_h);
};

} // namespace ps1
