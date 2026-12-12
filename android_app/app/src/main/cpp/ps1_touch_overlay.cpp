#include "ps1_touch_overlay.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ps1 {

namespace {

constexpr float kPi = 3.14159265358979323846f;

constexpr const char* kOverlayVert = R"(#version 300 es
precision highp float;
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec4 aColor;
uniform vec2 uRes;
out vec4 vColor;
void main() {
    vec2 ndc = (aPos / uRes) * 2.0 - 1.0;
    ndc.y = -ndc.y;
    gl_Position = vec4(ndc, 0.0, 1.0);
    vColor = aColor;
}
)";

constexpr const char* kOverlayFrag = R"(#version 300 es
precision mediump float;
in vec4 vColor;
out vec4 fragColor;
void main() {
    fragColor = vColor;
}
)";

GLuint compile_ov_shader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    return s;
}

struct Glyph {
    char c;
    uint8_t rows[7];
};

const Glyph kGlyphs[] = {
    {'A', {0b01110, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001}},
    {'B', {0b11110, 0b10001, 0b10001, 0b11110, 0b10001, 0b10001, 0b11110}},
    {'C', {0b01110, 0b10001, 0b10000, 0b10000, 0b10000, 0b10001, 0b01110}},
    {'D', {0b11110, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b11110}},
    {'E', {0b11111, 0b10000, 0b10000, 0b11110, 0b10000, 0b10000, 0b11111}},
    {'F', {0b11111, 0b10000, 0b10000, 0b11110, 0b10000, 0b10000, 0b10000}},
    {'G', {0b01110, 0b10001, 0b10000, 0b10111, 0b10001, 0b10001, 0b01111}},
    {'H', {0b10001, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001}},
    {'I', {0b01110, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110}},
    {'J', {0b00111, 0b00010, 0b00010, 0b00010, 0b00010, 0b10010, 0b01100}},
    {'K', {0b10001, 0b10010, 0b10100, 0b11000, 0b10100, 0b10010, 0b10001}},
    {'L', {0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b11111}},
    {'M', {0b10001, 0b11011, 0b10101, 0b10101, 0b10001, 0b10001, 0b10001}},
    {'N', {0b10001, 0b11001, 0b10101, 0b10011, 0b10001, 0b10001, 0b10001}},
    {'O', {0b01110, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110}},
    {'P', {0b11110, 0b10001, 0b10001, 0b11110, 0b10000, 0b10000, 0b10000}},
    {'Q', {0b01110, 0b10001, 0b10001, 0b10001, 0b10101, 0b10010, 0b01101}},
    {'R', {0b11110, 0b10001, 0b10001, 0b11110, 0b10100, 0b10010, 0b10001}},
    {'S', {0b01111, 0b10000, 0b10000, 0b01110, 0b00001, 0b00001, 0b11110}},
    {'T', {0b11111, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100}},
    {'U', {0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110}},
    {'V', {0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01010, 0b00100}},
    {'W', {0b10001, 0b10001, 0b10001, 0b10101, 0b10101, 0b11011, 0b10001}},
    {'X', {0b10001, 0b10001, 0b01010, 0b00100, 0b01010, 0b10001, 0b10001}},
    {'Y', {0b10001, 0b10001, 0b01010, 0b00100, 0b00100, 0b00100, 0b00100}},
    {'Z', {0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b10000, 0b11111}},
    {'0', {0b01110, 0b10001, 0b10011, 0b10101, 0b11001, 0b10001, 0b01110}},
    {'1', {0b00100, 0b01100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110}},
    {'2', {0b01110, 0b10001, 0b00001, 0b00010, 0b00100, 0b01000, 0b11111}},
    {'3', {0b11110, 0b00001, 0b00001, 0b01110, 0b00001, 0b00001, 0b11110}},
    {'4', {0b00010, 0b00110, 0b01010, 0b10010, 0b11111, 0b00010, 0b00010}},
    {'5', {0b11111, 0b10000, 0b10000, 0b11110, 0b00001, 0b00001, 0b11110}},
    {'6', {0b01110, 0b10000, 0b10000, 0b11110, 0b10001, 0b10001, 0b01110}},
    {'7', {0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b01000, 0b01000}},
    {'8', {0b01110, 0b10001, 0b10001, 0b01110, 0b10001, 0b10001, 0b01110}},
    {'9', {0b01110, 0b10001, 0b10001, 0b01111, 0b00001, 0b00001, 0b01110}},
};

const Glyph* find_glyph(char c) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    for (const auto& glyph : kGlyphs) {
        if (glyph.c == c) return &glyph;
    }
    return nullptr;
}

} // namespace

bool TouchOverlay::init() {
    // Compact precision D-Pad sits above the primary Left Analog Stick;
    // right side holds the 4 PS1 action buttons on a wooden medallion.
    buttons_ = {{
        {PAD_UP,       0.105f, 0.365f, 0.032f, 0.032f, TouchIcon::Up,       false},
        {PAD_DOWN,     0.105f, 0.495f, 0.032f, 0.032f, TouchIcon::Down,     false},
        {PAD_LEFT,     0.068f, 0.430f, 0.032f, 0.032f, TouchIcon::Left,     false},
        {PAD_RIGHT,    0.142f, 0.430f, 0.032f, 0.032f, TouchIcon::Right,    false},
        {PAD_TRIANGLE, 0.875f, 0.560f, 0.054f, 0.054f, TouchIcon::Triangle, false},
        {PAD_CROSS,    0.875f, 0.800f, 0.054f, 0.054f, TouchIcon::Cross,    false},
        {PAD_SQUARE,   0.812f, 0.680f, 0.054f, 0.054f, TouchIcon::Square,   false},
        {PAD_CIRCLE,   0.938f, 0.680f, 0.054f, 0.054f, TouchIcon::Circle,   false},
        {PAD_L1,       0.062f, 0.115f, 0.060f, 0.040f, TouchIcon::L1,       false},
        {PAD_L2,       0.062f, 0.215f, 0.060f, 0.040f, TouchIcon::L2,       false},
        {PAD_R1,       0.938f, 0.115f, 0.060f, 0.040f, TouchIcon::R1,       false},
        {PAD_R2,       0.938f, 0.215f, 0.060f, 0.040f, TouchIcon::R2,       false},
        {PAD_SELECT,   0.435f, 0.935f, 0.075f, 0.034f, TouchIcon::Select,   false},
        {PAD_START,    0.565f, 0.935f, 0.075f, 0.034f, TouchIcon::Start,    false},
    }};

    reset_analog();

    GLuint vs = compile_ov_shader(GL_VERTEX_SHADER, kOverlayVert);
    GLuint fs = compile_ov_shader(GL_FRAGMENT_SHADER, kOverlayFrag);
    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);
    glLinkProgram(program_);
    glDeleteShader(vs);
    glDeleteShader(fs);
    u_res_loc_ = glGetUniformLocation(program_, "uRes");

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float),
                          reinterpret_cast<void*>(2 * sizeof(float)));
    glBindVertexArray(0);
    return program_ != 0;
}

void TouchOverlay::shutdown() {
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
    if (program_) glDeleteProgram(program_);
    vbo_ = vao_ = program_ = 0;
    vertices_.clear();
}

void TouchOverlay::set_viewport(int surface_w, int surface_h) {
    if (surface_w > 0 && surface_h > 0) {
        aspect_ = static_cast<float>(surface_w) / static_cast<float>(surface_h);
    }
}

bool TouchOverlay::is_in_analog_zone(float norm_x, float norm_y) const {
    const float dx = (norm_x - analog_home_cx_) * aspect_;
    const float dy = norm_y - analog_home_cy_;
    const float dist = std::sqrt(dx * dx + dy * dy);
    // Generous touch capture around lower-left stick, without stealing D-pad
    return dist <= analog_radius_h_ * 1.65f && norm_y >= 0.54f && norm_x <= 0.34f;
}

void TouchOverlay::reset_analog() {
    analog_pointer_id_ = -1;
    analog_base_cx_ = analog_home_cx_;
    analog_base_cy_ = analog_home_cy_;
    analog_norm_dx_ = 0.0f;
    analog_norm_dy_ = 0.0f;
    analog_x_ = 0x80u;
    analog_y_ = 0x80u;
    analog_dpad_bits_ = 0u;
}

void TouchOverlay::update_analog_from_pointer(float norm_x, float norm_y) {
    float dx = (norm_x - analog_base_cx_) * aspect_;
    float dy = norm_y - analog_base_cy_;
    const float max_r = analog_radius_h_ * 0.85f;
    const float dist = std::sqrt(dx * dx + dy * dy);
    if (dist > max_r && dist > 0.0001f) {
        dx = dx / dist * max_r;
        dy = dy / dist * max_r;
    }

    analog_norm_dx_ = std::clamp(dx / max_r, -1.0f, 1.0f);
    analog_norm_dy_ = std::clamp(dy / max_r, -1.0f, 1.0f);

    const float mag = std::sqrt(analog_norm_dx_ * analog_norm_dx_ +
                                analog_norm_dy_ * analog_norm_dy_);
    constexpr float kDeadzone = 0.20f;
    if (mag < kDeadzone) {
        analog_x_ = 0x80u;
        analog_y_ = 0x80u;
        analog_dpad_bits_ = 0u;
        return;
    }

    // Rescale smoothly outside deadzone so full walk/run speed is easy to reach
    const float scaled = std::clamp((mag - kDeadzone) / (1.0f - kDeadzone), 0.0f, 1.0f);
    const float nx = (analog_norm_dx_ / mag) * scaled;
    const float ny = (analog_norm_dy_ / mag) * scaled;

    analog_x_ = static_cast<uint8_t>(std::clamp(128.0f + nx * 127.0f, 0.0f, 255.0f));
    analog_y_ = static_cast<uint8_t>(std::clamp(128.0f + ny * 127.0f, 0.0f, 255.0f));

    // Also drive 8-way D-Pad directions so Harvest Moon BTN responds in both
    // digital and DualShock analog states seamlessly.
    uint16_t bits = 0u;
    constexpr float kAxisThreshold = 0.36f;
    if (ny < -kAxisThreshold) bits |= PAD_UP;
    if (ny >  kAxisThreshold) bits |= PAD_DOWN;
    if (nx < -kAxisThreshold) bits |= PAD_LEFT;
    if (nx >  kAxisThreshold) bits |= PAD_RIGHT;
    analog_dpad_bits_ = bits;
}

void TouchOverlay::handle_pointer_down(int pointer_id, float norm_x, float norm_y) {
    if (analog_pointer_id_ == -1 && is_in_analog_zone(norm_x, norm_y)) {
        analog_pointer_id_ = pointer_id;
        // Slight floating anchor within 35% of home center for thumb comfort
        const float dx = (norm_x - analog_home_cx_) * aspect_;
        const float dy = norm_y - analog_home_cy_;
        const float dist = std::sqrt(dx * dx + dy * dy);
        if (dist <= analog_radius_h_ * 0.45f) {
            analog_base_cx_ = norm_x;
            analog_base_cy_ = norm_y;
        } else {
            analog_base_cx_ = analog_home_cx_;
            analog_base_cy_ = analog_home_cy_;
        }
        update_analog_from_pointer(norm_x, norm_y);
        return;
    }

    for (auto& p : pointers_) {
        if (p.id == -1 || p.id == pointer_id) {
            p = {pointer_id, norm_x, norm_y};
            break;
        }
    }
    recompute_pressed();
}

void TouchOverlay::handle_pointer_move(int pointer_id, float norm_x, float norm_y) {
    if (pointer_id == analog_pointer_id_) {
        update_analog_from_pointer(norm_x, norm_y);
        return;
    }
    for (auto& p : pointers_) {
        if (p.id == pointer_id) {
            p.x = norm_x;
            p.y = norm_y;
            break;
        }
    }
    recompute_pressed();
}

void TouchOverlay::handle_pointer_up(int pointer_id) {
    if (pointer_id == analog_pointer_id_) {
        reset_analog();
        return;
    }
    for (auto& p : pointers_) {
        if (p.id == pointer_id) p.id = -1;
    }
    recompute_pressed();
}

void TouchOverlay::clear_all() {
    reset_analog();
    for (auto& p : pointers_) p.id = -1;
    recompute_pressed();
}

bool TouchOverlay::hit_test(const TouchButtonRect& button, float norm_x,
                            float norm_y) const {
    const float dx = (norm_x - button.cx) * aspect_;
    const float dy = norm_y - button.cy;
    return std::fabs(dx) <= button.rx * 1.12f && std::fabs(dy) <= button.ry * 1.12f;
}

void TouchOverlay::recompute_pressed() {
    for (auto& b : buttons_) {
        b.pressed = false;
        for (const auto& p : pointers_) {
            if (p.id == -1) continue;
            if (hit_test(b, p.x, p.y)) {
                b.pressed = true;
                break;
            }
        }
    }
}

uint16_t TouchOverlay::pad_mask() const {
    uint16_t mask = 0xFFFFu;
    for (const auto& b : buttons_) {
        if (b.pressed) mask &= static_cast<uint16_t>(~b.btn);
    }
    mask &= static_cast<uint16_t>(~analog_dpad_bits_);
    return mask;
}

void TouchOverlay::add_vertex(float x, float y, float r, float g, float b, float a) {
    vertices_.push_back(x);
    vertices_.push_back(y);
    vertices_.push_back(r);
    vertices_.push_back(g);
    vertices_.push_back(b);
    vertices_.push_back(a);
}

void TouchOverlay::add_quad(float x0, float y0, float x1, float y1, float r, float g,
                            float b, float a) {
    add_vertex(x0, y0, r, g, b, a);
    add_vertex(x1, y0, r, g, b, a);
    add_vertex(x0, y1, r, g, b, a);
    add_vertex(x1, y0, r, g, b, a);
    add_vertex(x1, y1, r, g, b, a);
    add_vertex(x0, y1, r, g, b, a);
}

void TouchOverlay::add_triangle(float x0, float y0, float x1, float y1, float x2,
                                float y2, float r, float g, float b, float a) {
    add_vertex(x0, y0, r, g, b, a);
    add_vertex(x1, y1, r, g, b, a);
    add_vertex(x2, y2, r, g, b, a);
}

void TouchOverlay::add_line(float x0, float y0, float x1, float y1, float thickness,
                            float r, float g, float b, float a) {
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 0.001f) return;
    const float nx = -dy / len * thickness * 0.5f;
    const float ny = dx / len * thickness * 0.5f;
    add_quad(x0 - nx, y0 - ny, x1 + nx, y1 + ny, r, g, b, a);
}

void TouchOverlay::add_rect_outline(float x0, float y0, float x1, float y1,
                                    float thickness, float r, float g, float b,
                                    float a) {
    add_quad(x0, y0, x1, y0 + thickness, r, g, b, a);
    add_quad(x0, y1 - thickness, x1, y1, r, g, b, a);
    add_quad(x0, y0, x0 + thickness, y1, r, g, b, a);
    add_quad(x1 - thickness, y0, x1, y1, r, g, b, a);
}

void TouchOverlay::add_circle(float cx, float cy, float radius, int segments,
                              float r, float g, float b, float a) {
    for (int i = 0; i < segments; ++i) {
        const float a0 = static_cast<float>(i) * 2.0f * kPi /
                         static_cast<float>(segments);
        const float a1 = static_cast<float>(i + 1) * 2.0f * kPi /
                         static_cast<float>(segments);
        add_triangle(cx, cy, cx + std::cos(a0) * radius, cy + std::sin(a0) * radius,
                     cx + std::cos(a1) * radius, cy + std::sin(a1) * radius, r, g, b, a);
    }
}

void TouchOverlay::add_ring(float cx, float cy, float radius, float thickness,
                            int segments, float r, float g, float b, float a) {
    const float inner = std::max(0.5f, radius - thickness);
    for (int i = 0; i < segments; ++i) {
        const float a0 = static_cast<float>(i) * 2.0f * kPi /
                         static_cast<float>(segments);
        const float a1 = static_cast<float>(i + 1) * 2.0f * kPi /
                         static_cast<float>(segments);
        const float c0 = std::cos(a0), s0 = std::sin(a0);
        const float c1 = std::cos(a1), s1 = std::sin(a1);
        add_triangle(cx + c0 * inner, cy + s0 * inner, cx + c1 * inner, cy + s1 * inner,
                     cx + c0 * radius, cy + s0 * radius, r, g, b, a);
        add_triangle(cx + c1 * inner, cy + s1 * inner, cx + c1 * radius, cy + s1 * radius,
                     cx + c0 * radius, cy + s0 * radius, r, g, b, a);
    }
}

// Rustic Harvest Moon wooden signboard plaque with brass corner rivets
void TouchOverlay::add_wood_plaque(float x0, float y0, float x1, float y1,
                                   float border_t, bool pressed, float alpha) {
    const float shadow_off = border_t * 1.2f;
    // Drop shadow
    add_quad(x0 + shadow_off, y0 + shadow_off, x1 + shadow_off, y1 + shadow_off,
             0.06f, 0.03f, 0.01f, 0.45f * alpha);

    // Rich barn-wood base & warm honey-oak bevel
    if (pressed) {
        add_quad(x0, y0, x1, y1, 0.48f, 0.30f, 0.14f, 0.88f * alpha);
        add_quad(x0 + border_t, y0 + border_t, x1 - border_t, y1 - border_t,
                 0.60f, 0.39f, 0.18f, 0.90f * alpha);
    } else {
        add_quad(x0, y0, x1, y1, 0.25f, 0.15f, 0.07f, 0.72f * alpha);
        add_quad(x0 + border_t, y0 + border_t, x1 - border_t, y1 - border_t,
                 0.36f, 0.22f, 0.11f, 0.76f * alpha);
    }

    // Subtle wood-grain horizontal plank stripe
    const float mid_y = (y0 + y1) * 0.5f;
    add_quad(x0 + border_t * 1.5f, mid_y - border_t * 0.3f,
             x1 - border_t * 1.5f, mid_y + border_t * 0.3f,
             0.18f, 0.10f, 0.04f, 0.35f * alpha);

    // Harvest gold border
    const float gr = pressed ? 1.00f : 0.90f;
    const float gg = pressed ? 0.88f : 0.72f;
    const float gb = pressed ? 0.42f : 0.30f;
    add_rect_outline(x0, y0, x1, y1, border_t, gr, gg, gb, (pressed ? 1.0f : 0.86f) * alpha);

    // Brass corner rivets
    const float inset = border_t * 2.1f;
    const float rivet_r = std::max(1.8f, border_t * 0.85f);
    add_circle(x0 + inset, y0 + inset, rivet_r, 10, gr, gg, gb, 0.90f * alpha);
    add_circle(x1 - inset, y0 + inset, rivet_r, 10, gr, gg, gb, 0.90f * alpha);
    add_circle(x0 + inset, y1 - inset, rivet_r, 10, gr, gg, gb, 0.90f * alpha);
    add_circle(x1 - inset, y1 - inset, rivet_r, 10, gr, gg, gb, 0.90f * alpha);
}

void TouchOverlay::add_text(float cx, float cy, float pixel, const char* text, float r,
                            float g, float b, float a) {
    if (!text || !*text) return;
    const int len = static_cast<int>(std::strlen(text));
    const float total_w = static_cast<float>(len) * 6.0f * pixel - pixel;
    float x = cx - total_w * 0.5f;
    const float y = cy - 7.0f * pixel * 0.5f;
    for (int i = 0; i < len; ++i) {
        const Glyph* glyph = find_glyph(text[i]);
        if (glyph) {
            for (int row = 0; row < 7; ++row) {
                for (int col = 0; col < 5; ++col) {
                    if (glyph->rows[row] & (1u << (4 - col))) {
                        add_quad(x + static_cast<float>(col) * pixel,
                                 y + static_cast<float>(row) * pixel,
                                 x + static_cast<float>(col + 1) * pixel,
                                 y + static_cast<float>(row + 1) * pixel, r, g, b, a);
                    }
                }
            }
        }
        x += 6.0f * pixel;
    }
}

void TouchOverlay::draw_analog_stick(int surface_w, int surface_h) {
    const float fw = static_cast<float>(surface_w);
    const float fh = static_cast<float>(surface_h);
    const float base_x = analog_base_cx_ * fw;
    const float base_y = analog_base_cy_ * fh;
    const float outer_r = analog_radius_h_ * fh;
    const float border_t = std::max(2.2f, fh * 0.005f);
    const bool active = (analog_pointer_id_ != -1);

    // Outer wooden socket & meadow-moss ring
    add_circle(base_x + border_t, base_y + border_t * 1.4f, outer_r * 1.03f, 36,
               0.05f, 0.03f, 0.01f, 0.42f);
    add_circle(base_x, base_y, outer_r, 36,
               0.24f, 0.14f, 0.07f, active ? 0.68f : 0.48f);
    add_circle(base_x, base_y, outer_r * 0.84f, 32,
               0.15f, 0.09f, 0.04f, active ? 0.72f : 0.50f);

    // Harvest-gold outer rim + subtle meadow-green inner accent ring
    add_ring(base_x, base_y, outer_r, border_t * 1.15f, 36,
             active ? 1.00f : 0.90f, active ? 0.86f : 0.71f, active ? 0.40f : 0.28f,
             active ? 0.96f : 0.78f);
    add_ring(base_x, base_y, outer_r * 0.84f, std::max(1.2f, border_t * 0.55f), 32,
             0.38f, 0.68f, 0.30f, active ? 0.65f : 0.38f);

    // 8 compass tick notches around the wooden socket
    for (int i = 0; i < 8; ++i) {
        const float ang = static_cast<float>(i) * (kPi * 0.25f);
        const float r0 = outer_r * 0.68f;
        const float r1 = outer_r * 0.80f;
        add_line(base_x + std::cos(ang) * r0, base_y + std::sin(ang) * r0,
                 base_x + std::cos(ang) * r1, base_y + std::sin(ang) * r1,
                 std::max(1.5f, border_t * 0.65f), 0.92f, 0.76f, 0.36f,
                 active ? 0.70f : 0.38f);
    }

    // Thumbstick shaft & movable oak-and-gold cap
    const float max_travel = outer_r * 0.58f;
    const float knob_x = base_x + analog_norm_dx_ * max_travel;
    const float knob_y = base_y + analog_norm_dy_ * max_travel;
    const float knob_r = outer_r * 0.44f;

    if (active) {
        add_line(base_x, base_y, knob_x, knob_y, knob_r * 0.55f,
                 0.20f, 0.12f, 0.05f, 0.65f);
    }

    // Knob shadow
    add_circle(knob_x + border_t * 0.8f, knob_y + border_t * 1.2f, knob_r * 1.04f, 28,
               0.04f, 0.02f, 0.01f, 0.50f);
    // Warm oak thumb cap
    add_circle(knob_x, knob_y, knob_r, 28,
               active ? 0.56f : 0.42f, active ? 0.36f : 0.26f, active ? 0.17f : 0.12f,
               active ? 0.94f : 0.78f);
    add_circle(knob_x, knob_y, knob_r * 0.72f, 24,
               active ? 0.68f : 0.50f, active ? 0.45f : 0.32f, active ? 0.22f : 0.16f,
               active ? 0.92f : 0.74f);
    // Gold ring & center grip dot
    add_ring(knob_x, knob_y, knob_r, border_t, 28,
             1.00f, 0.86f, 0.42f, active ? 1.0f : 0.82f);
    add_circle(knob_x, knob_y, knob_r * 0.20f, 16,
             0.96f, 0.82f, 0.42f, active ? 0.85f : 0.45f);
}

void TouchOverlay::draw_face_medallion(int surface_w, int surface_h) {
    // Subtle wooden backing disc connecting the 4 right-side PS1 action buttons
    const float cx = 0.875f * static_cast<float>(surface_w);
    const float cy = 0.680f * static_cast<float>(surface_h);
    const float r = 0.182f * static_cast<float>(surface_h);
    const float border_t = std::max(1.8f, static_cast<float>(surface_h) * 0.004f);

    add_circle(cx, cy, r, 40, 0.20f, 0.12f, 0.06f, 0.30f);
    add_ring(cx, cy, r, border_t, 40, 0.86f, 0.68f, 0.28f, 0.42f);
}

void TouchOverlay::draw_button(const TouchButtonRect& button, int surface_w,
                               int surface_h, float px_per_height) {
    (void)px_per_height;
    const float cx = button.cx * static_cast<float>(surface_w);
    const float cy = button.cy * static_cast<float>(surface_h);
    const float rx = button.rx * static_cast<float>(surface_h);
    const float ry = button.ry * static_cast<float>(surface_h);
    const float thickness = std::max(2.0f, static_cast<float>(surface_h) * 0.0045f);
    const bool pressed = button.pressed;

    const bool round = (button.icon != TouchIcon::L1 && button.icon != TouchIcon::L2 &&
                        button.icon != TouchIcon::R1 && button.icon != TouchIcon::R2 &&
                        button.icon != TouchIcon::Start &&
                        button.icon != TouchIcon::Select);

    if (round) {
        const float radius = std::min(rx, ry);
        // Drop shadow
        add_circle(cx + thickness * 0.7f, cy + thickness, radius * 1.02f, 28,
                   0.05f, 0.03f, 0.01f, 0.45f);
        // Warm oak button body
        add_circle(cx, cy, radius, 28,
                   pressed ? 0.55f : 0.32f,
                   pressed ? 0.36f : 0.20f,
                   pressed ? 0.17f : 0.09f,
                   pressed ? 0.90f : 0.64f);
        // Inner warm highlight disc
        add_circle(cx, cy, radius * 0.78f, 24,
                   pressed ? 0.65f : 0.40f,
                   pressed ? 0.43f : 0.25f,
                   pressed ? 0.21f : 0.12f,
                   pressed ? 0.88f : 0.56f);
        // Harvest-gold outer rim
        add_ring(cx, cy, radius, thickness, 28,
                 pressed ? 1.00f : 0.90f,
                 pressed ? 0.88f : 0.72f,
                 pressed ? 0.44f : 0.30f,
                 pressed ? 1.00f : 0.82f);
    } else {
        add_wood_plaque(cx - rx, cy - ry, cx + rx, cy + ry, thickness, pressed, 0.92f);
    }

    const float s = std::min(rx, ry) * 0.52f;
    switch (button.icon) {
        case TouchIcon::Up:
            add_line(cx - s, cy + s * 0.25f, cx, cy - s * 0.45f, thickness * 1.15f,
                     1.00f, 0.94f, 0.76f, 0.96f);
            add_line(cx, cy - s * 0.45f, cx + s, cy + s * 0.25f, thickness * 1.15f,
                     1.00f, 0.94f, 0.76f, 0.96f);
            break;
        case TouchIcon::Down:
            add_line(cx - s, cy - s * 0.25f, cx, cy + s * 0.45f, thickness * 1.15f,
                     1.00f, 0.94f, 0.76f, 0.96f);
            add_line(cx, cy + s * 0.45f, cx + s, cy - s * 0.25f, thickness * 1.15f,
                     1.00f, 0.94f, 0.76f, 0.96f);
            break;
        case TouchIcon::Left:
            add_line(cx + s * 0.25f, cy - s, cx - s * 0.45f, cy, thickness * 1.15f,
                     1.00f, 0.94f, 0.76f, 0.96f);
            add_line(cx - s * 0.45f, cy, cx + s * 0.25f, cy + s, thickness * 1.15f,
                     1.00f, 0.94f, 0.76f, 0.96f);
            break;
        case TouchIcon::Right:
            add_line(cx - s * 0.25f, cy - s, cx + s * 0.45f, cy, thickness * 1.15f,
                     1.00f, 0.94f, 0.76f, 0.96f);
            add_line(cx + s * 0.45f, cy, cx - s * 0.25f, cy + s, thickness * 1.15f,
                     1.00f, 0.94f, 0.76f, 0.96f);
            break;
        case TouchIcon::Triangle: {
            const float top_y = cy - s;
            const float bottom_y = cy + s * 0.65f;
            const float left_x = cx - s * 0.866f;
            const float right_x = cx + s * 0.866f;
            add_triangle(cx, top_y, left_x, bottom_y, right_x, bottom_y,
                         0.30f, 0.94f, 0.52f, pressed ? 0.48f : 0.24f);
            add_line(cx, top_y, left_x, bottom_y, thickness * 1.1f, 0.34f, 0.96f, 0.56f, 0.98f);
            add_line(left_x, bottom_y, right_x, bottom_y, thickness * 1.1f, 0.34f, 0.96f, 0.56f, 0.98f);
            add_line(right_x, bottom_y, cx, top_y, thickness * 1.1f, 0.34f, 0.96f, 0.56f, 0.98f);
            break;
        }
        case TouchIcon::Circle:
            add_ring(cx, cy, s * 0.92f, thickness * 1.1f, 28, 1.00f, 0.40f, 0.38f, 0.98f);
            break;
        case TouchIcon::Cross:
            add_line(cx - s * 0.72f, cy - s * 0.72f, cx + s * 0.72f, cy + s * 0.72f,
                     thickness * 1.2f, 0.42f, 0.74f, 1.00f, 0.98f);
            add_line(cx + s * 0.72f, cy - s * 0.72f, cx - s * 0.72f, cy + s * 0.72f,
                     thickness * 1.2f, 0.42f, 0.74f, 1.00f, 0.98f);
            break;
        case TouchIcon::Square:
            add_rect_outline(cx - s * 0.76f, cy - s * 0.76f, cx + s * 0.76f,
                             cy + s * 0.76f, thickness * 1.1f, 1.00f, 0.52f, 0.84f, 0.98f);
            break;
        case TouchIcon::L1:
        case TouchIcon::L2:
        case TouchIcon::R1:
        case TouchIcon::R2: {
            const char* label = button.icon == TouchIcon::L1 ? "L1"
                              : button.icon == TouchIcon::L2 ? "L2"
                              : button.icon == TouchIcon::R1 ? "R1" : "R2";
            const float pixel = std::clamp(static_cast<float>(surface_h) * 0.0072f,
                                           2.0f, 7.0f);
            add_text(cx + 1.0f, cy + 1.0f, pixel, label, 0.10f, 0.05f, 0.02f, 0.85f);
            add_text(cx, cy, pixel, label, 1.00f, 0.95f, 0.78f, 0.98f);
            break;
        }
        case TouchIcon::Start:
        case TouchIcon::Select: {
            const char* label = button.icon == TouchIcon::Start ? "START" : "SELECT";
            const float len = static_cast<float>(std::strlen(label));
            const float pixel = std::clamp((rx * 2.0f * 0.78f) / (6.0f * len),
                                           1.5f,
                                           static_cast<float>(surface_h) * 0.0062f);
            add_text(cx + 1.0f, cy + 1.0f, pixel, label, 0.10f, 0.05f, 0.02f, 0.85f);
            add_text(cx, cy, pixel, label, 1.00f, 0.95f, 0.78f, 0.98f);
            break;
        }
    }
}

void TouchOverlay::draw_vertices(int surface_w, int surface_h) {
    if (!program_ || vertices_.empty()) return;
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(program_);
    glUniform2f(u_res_loc_, static_cast<float>(surface_w), static_cast<float>(surface_h));
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices_.size() * sizeof(float)),
                 vertices_.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(vertices_.size() / 6));
    glBindVertexArray(0);
}

void TouchOverlay::render(int surface_w, int surface_h) {
    if (!program_ || surface_w <= 0 || surface_h <= 0) return;
    set_viewport(surface_w, surface_h);

    vertices_.clear();
    vertices_.reserve(buttons_.size() * 640 + 2048);
    draw_face_medallion(surface_w, surface_h);
    draw_analog_stick(surface_w, surface_h);
    const float px_per_height = static_cast<float>(surface_h);
    for (const auto& button : buttons_) {
        draw_button(button, surface_w, surface_h, px_per_height);
    }
    draw_vertices(surface_w, surface_h);
}

void TouchOverlay::render_status_line(int surface_w, int surface_h, const std::string& text,
                                      float center_y_frac, float alpha) {
    if (!program_ || surface_w <= 0 || surface_h <= 0 || text.empty()) return;
    const float pixel = std::clamp(static_cast<float>(surface_h) * 0.0085f, 2.5f, 7.0f);
    const float cx = static_cast<float>(surface_w) * 0.5f;
    const float cy = static_cast<float>(surface_h) * center_y_frac;
    vertices_.clear();
    add_text(cx + 1.0f, cy + 1.0f, pixel, text.c_str(), 0.0f, 0.0f, 0.0f, alpha * 0.8f);
    add_text(cx, cy, pixel, text.c_str(), 1.0f, 0.95f, 0.78f, alpha);
    draw_vertices(surface_w, surface_h);
}

void TouchOverlay::render_message(int surface_w, int surface_h, const std::string& text,
                                  float alpha) {
    if (!program_ || surface_w <= 0 || surface_h <= 0 || text.empty()) return;

    const float pixel = std::clamp(static_cast<float>(surface_h) * 0.006f, 2.0f, 5.5f);
    const int max_chars = std::max(16, static_cast<int>(
        static_cast<float>(surface_w) * 0.86f / (6.0f * pixel)));
    const int max_lines = 8;
    std::vector<std::string> lines;
    std::string current;
    std::string word;
    auto flush_word = [&]() {
        if (word.empty()) return;
        if (!current.empty() &&
            static_cast<int>(current.size() + 1 + word.size()) > max_chars) {
            lines.push_back(current);
            current.clear();
        }
        if (!current.empty()) current.push_back(' ');
        current += word;
        word.clear();
    };
    for (char ch : text) {
        if (ch == ' ' || ch == '\n') {
            flush_word();
            if (ch == '\n' && !current.empty()) {
                lines.push_back(current);
                current.clear();
            }
        } else {
            word.push_back(ch);
        }
        if (static_cast<int>(lines.size()) >= max_lines) break;
    }
    flush_word();
    if (!current.empty() && static_cast<int>(lines.size()) < max_lines) {
        lines.push_back(current);
    }

    const float line_h = 9.0f * pixel;
    const float panel_w = static_cast<float>(surface_w) * 0.94f;
    const float panel_h = (static_cast<float>(lines.size()) * line_h) + 6.0f * pixel;
    const float panel_x = (static_cast<float>(surface_w) - panel_w) * 0.5f;
    const float panel_y = static_cast<float>(surface_h) * 0.30f;

    vertices_.clear();
    add_wood_plaque(panel_x, panel_y, panel_x + panel_w, panel_y + panel_h,
                    2.0f, false, alpha);
    const float cx = static_cast<float>(surface_w) * 0.5f;
    for (size_t i = 0; i < lines.size(); ++i) {
        const float cy = panel_y + 3.0f * pixel + (static_cast<float>(i) + 0.5f) * line_h;
        add_text(cx, cy, pixel, lines[i].c_str(), 1.0f, 0.92f, 0.72f, alpha);
    }
    draw_vertices(surface_w, surface_h);
}

} // namespace ps1
