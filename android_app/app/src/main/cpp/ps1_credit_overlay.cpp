#include "ps1_credit_overlay.hpp"

#include <algorithm>
#include <cstring>
#include <vector>

namespace ps1 {

namespace {

constexpr const char* kCreditVert = R"(#version 300 es
precision highp float;
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
uniform vec2 uRes;
out vec2 vUV;
void main() {
    vec2 ndc = (aPos / uRes) * 2.0 - 1.0;
    ndc.y = -ndc.y;
    gl_Position = vec4(ndc, 0.0, 1.0);
    vUV = aUV;
}
)";

constexpr const char* kCreditFrag = R"(#version 300 es
precision mediump float;
uniform sampler2D uTex;
uniform float uAlpha;
uniform vec4 uTint;
in vec2 vUV;
out vec4 fragColor;
void main() {
    vec4 c = texture(uTex, vUV);
    fragColor = vec4(c.rgb * uTint.rgb, c.a * uAlpha * uTint.a);
}
)";

GLuint compile_credit_shader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    return s;
}

} // namespace

bool CreditOverlay::load_rgba_asset(AAssetManager* mgr, const char* path, RgbaTexture& out) {
    if (!mgr) return false;
    AAsset* asset = AAssetManager_open(mgr, path, AASSET_MODE_BUFFER);
    if (!asset) return false;
    const size_t len = static_cast<size_t>(AAsset_getLength(asset));
    if (len < 8) {
        AAsset_close(asset);
        return false;
    }
    std::vector<uint8_t> data(len);
    AAsset_read(asset, data.data(), len);
    AAsset_close(asset);

    std::memcpy(&out.width, data.data(), 4);
    std::memcpy(&out.height, data.data() + 4, 4);
    const size_t expected = 8u + static_cast<size_t>(out.width) * out.height * 4u;
    if (len < expected) return false;

    glGenTextures(1, &out.tex_id);
    glBindTexture(GL_TEXTURE_2D, out.tex_id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, static_cast<GLsizei>(out.width),
                 static_cast<GLsizei>(out.height), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 data.data() + 8);
    return out.tex_id != 0;
}

bool CreditOverlay::init(AAssetManager* mgr) {
    GLuint vs = compile_credit_shader(GL_VERTEX_SHADER, kCreditVert);
    GLuint fs = compile_credit_shader(GL_FRAGMENT_SHADER, kCreditFrag);
    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);
    glLinkProgram(program_);
    glDeleteShader(vs);
    glDeleteShader(fs);

    u_res_loc_ = glGetUniformLocation(program_, "uRes");
    u_tex_loc_ = glGetUniformLocation(program_, "uTex");
    u_alpha_loc_ = glGetUniformLocation(program_, "uAlpha");
    u_tint_loc_ = glGetUniformLocation(program_, "uTint");

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(2 * sizeof(float)));

    const bool ok1 = load_rgba_asset(mgr, "ui/credit_splash.rgba", splash_tex_);
    const bool ok2 = load_rgba_asset(mgr, "ui/credit_watermark.rgba", watermark_tex_);

    const uint8_t white[4] = {255, 255, 255, 255};
    glGenTextures(1, &white_tex_.tex_id);
    glBindTexture(GL_TEXTURE_2D, white_tex_.tex_id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
    white_tex_.width = white_tex_.height = 1;

    return program_ != 0 && ok1 && ok2 && white_tex_.tex_id != 0;
}

void CreditOverlay::shutdown() {
    if (splash_tex_.tex_id) glDeleteTextures(1, &splash_tex_.tex_id);
    if (watermark_tex_.tex_id) glDeleteTextures(1, &watermark_tex_.tex_id);
    if (white_tex_.tex_id) glDeleteTextures(1, &white_tex_.tex_id);
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
    if (program_) glDeleteProgram(program_);
    splash_tex_ = {};
    watermark_tex_ = {};
    white_tex_ = {};
    vbo_ = vao_ = program_ = 0;
}

void CreditOverlay::draw_quad(const RgbaTexture& tex, int surface_w, int surface_h,
                              float x, float y, float w, float h, float alpha,
                              float tint_r, float tint_g, float tint_b) {
    if (!program_ || !tex.tex_id || alpha <= 0.001f) return;

    const float verts[24] = {
        x,     y,     0.0f, 0.0f,
        x + w, y,     1.0f, 0.0f,
        x,     y + h, 0.0f, 1.0f,
        x + w, y,     1.0f, 0.0f,
        x + w, y + h, 1.0f, 1.0f,
        x,     y + h, 0.0f, 1.0f,
    };

    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glUseProgram(program_);
    glUniform2f(u_res_loc_, static_cast<float>(surface_w), static_cast<float>(surface_h));
    glUniform1f(u_alpha_loc_, alpha);
    glUniform4f(u_tint_loc_, tint_r, tint_g, tint_b, 1.0f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex.tex_id);
    glUniform1i(u_tex_loc_, 0);

    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void CreditOverlay::render_splash(int surface_w, int surface_h, float alpha) {
    const float fw = static_cast<float>(surface_w);
    const float fh = static_cast<float>(surface_h);
    const float w = fw * 0.62f;
    const float aspect = (splash_tex_.width > 0)
        ? (static_cast<float>(splash_tex_.height) / static_cast<float>(splash_tex_.width))
        : 0.125f;
    const float h = w * aspect;
    const float x = (fw - w) * 0.5f;
    const float y = fh * 0.58f - h * 0.5f;
    draw_quad(splash_tex_, surface_w, surface_h, x, y, w, h, alpha);
}

void CreditOverlay::render_title_watermark(int surface_w, int surface_h, float alpha) {
    const float fw = static_cast<float>(surface_w);
    const float fh = static_cast<float>(surface_h);
    const float w = fw * 0.24f;
    const float aspect = (watermark_tex_.width > 0)
        ? (static_cast<float>(watermark_tex_.height) / static_cast<float>(watermark_tex_.width))
        : 0.156f;
    const float h = w * aspect;
    const float margin_x = fw * 0.025f;
    const float margin_y = fh * 0.025f;
    draw_quad(watermark_tex_, surface_w, surface_h,
              fw - w - margin_x, fh - h - margin_y, w, h, alpha);
}

void CreditOverlay::render_loading_bar(int surface_w, int surface_h, float progress) {
    if (!white_tex_.tex_id || surface_w <= 0 || surface_h <= 0) return;
    const float fw = static_cast<float>(surface_w);
    const float fh = static_cast<float>(surface_h);
    const float bar_w = fw * 0.34f;
    const float bar_h = std::max(4.0f, fh * 0.010f);
    const float x = (fw - bar_w) * 0.5f;
    const float y = fh * 0.72f;
    const float p = std::clamp(progress, 0.0f, 1.0f);

    draw_quad(white_tex_, surface_w, surface_h, x, y, bar_w, bar_h, 0.30f,
              0.75f, 0.80f, 0.85f);
    if (p > 0.001f) {
        draw_quad(white_tex_, surface_w, surface_h, x, y, bar_w * p, bar_h, 0.95f,
                  0.20f, 0.90f, 0.55f);
    }
}

} // namespace ps1
