#include "ps1_touch_overlay.hpp"

#include <cmath>
#include <vector>

namespace ps1 {

namespace {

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

} // namespace

bool TouchOverlay::init() {
    buttons_ = {{
        // Left D-Pad
        {PAD_UP,       0.14f, 0.55f, 0.055f, false},
        {PAD_DOWN,     0.14f, 0.81f, 0.055f, false},
        {PAD_LEFT,     0.07f, 0.68f, 0.055f, false},
        {PAD_RIGHT,    0.21f, 0.68f, 0.055f, false},
        // Right Face Buttons
        {PAD_TRIANGLE, 0.86f, 0.55f, 0.055f, false},
        {PAD_CROSS,    0.86f, 0.81f, 0.055f, false},
        {PAD_SQUARE,   0.79f, 0.68f, 0.055f, false},
        {PAD_CIRCLE,   0.93f, 0.68f, 0.055f, false},
        // Shoulder Triggers
        {PAD_L1,       0.10f, 0.22f, 0.055f, false},
        {PAD_L2,       0.10f, 0.10f, 0.055f, false},
        {PAD_R1,       0.90f, 0.22f, 0.055f, false},
        {PAD_R2,       0.90f, 0.10f, 0.055f, false},
        // Center Start / Select
        {PAD_SELECT,   0.42f, 0.90f, 0.045f, false},
        {PAD_START,    0.58f, 0.90f, 0.045f, false},
    }};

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
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(2 * sizeof(float)));
    return program_ != 0;
}

void TouchOverlay::shutdown() {
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
    if (program_) glDeleteProgram(program_);
    vbo_ = vao_ = program_ = 0;
}

void TouchOverlay::handle_pointer_down(int pointer_id, float norm_x, float norm_y) {
    for (auto& p : pointers_) {
        if (p.id == -1 || p.id == pointer_id) {
            p = {pointer_id, norm_x, norm_y};
            break;
        }
    }
    recompute_pressed();
}

void TouchOverlay::handle_pointer_move(int pointer_id, float norm_x, float norm_y) {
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
    for (auto& p : pointers_) {
        if (p.id == pointer_id) {
            p.id = -1;
        }
    }
    recompute_pressed();
}

void TouchOverlay::clear_all() {
    for (auto& p : pointers_) p.id = -1;
    recompute_pressed();
}

void TouchOverlay::recompute_pressed() {
    for (auto& b : buttons_) {
        b.pressed = false;
        for (const auto& p : pointers_) {
            if (p.id == -1) continue;
            const float dx = p.x - b.cx;
            const float dy = p.y - b.cy;
            if ((dx * dx + dy * dy) <= (b.radius * b.radius * 1.44f)) {
                b.pressed = true;
                break;
            }
        }
    }
}

uint16_t TouchOverlay::pad_mask() const {
    uint16_t mask = 0xFFFFu;
    for (const auto& b : buttons_) {
        if (b.pressed) {
            mask &= static_cast<uint16_t>(~b.btn);
        }
    }
    return mask;
}

void TouchOverlay::render(int surface_w, int surface_h) {
    if (!program_) return;
    std::vector<float> verts;
    verts.reserve(buttons_.size() * 6 * 6);

    const float fw = static_cast<float>(surface_w);
    const float fh = static_cast<float>(surface_h);

    for (const auto& b : buttons_) {
        const float x = b.cx * fw;
        const float y = b.cy * fh;
        const float r = b.radius * fh;
        const float alpha = b.pressed ? 0.55f : 0.24f;
        const float cr = (b.btn == PAD_CIRCLE) ? 0.95f : (b.btn == PAD_SQUARE ? 0.90f : 0.85f);
        const float cg = (b.btn == PAD_TRIANGLE) ? 0.95f : 0.85f;
        const float cb = (b.btn == PAD_CROSS) ? 0.95f : 0.85f;

        const float pts[6][2] = {
            {x - r, y - r}, {x + r, y - r}, {x - r, y + r},
            {x + r, y - r}, {x + r, y + r}, {x - r, y + r}
        };
        for (const auto& pt : pts) {
            verts.push_back(pt[0]);
            verts.push_back(pt[1]);
            verts.push_back(cr);
            verts.push_back(cg);
            verts.push_back(cb);
            verts.push_back(alpha);
        }
    }

    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(program_);
    glUniform2f(u_res_loc_, fw, fh);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(float)), verts.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(verts.size() / 6));
}

} // namespace ps1
