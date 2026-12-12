#include "retro_video.hpp"

#include <android/log.h>
#include <algorithm>
#include <cstring>
#include <vector>

#define LOG_TAG "HMBTN_VIDEO"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace retro {

namespace {

constexpr const char* kVert = R"(#version 300 es
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
out vec2 vUV;
void main() {
    gl_Position = vec4(aPos, 0.0, 1.0);
    vUV = aUV;
}
)";

constexpr const char* kFrag = R"(#version 300 es
precision highp float;
uniform sampler2D uTex;
in vec2 vUV;
out vec4 fragColor;
void main() {
    fragColor = vec4(texture(uTex, vUV).rgb, 1.0);
}
)";

GLuint compile_shader(GLenum type, const char* src) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &src, nullptr);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE) {
        char log[1024];
        GLsizei len = 0;
        glGetShaderInfoLog(shader, sizeof(log), &len, log);
        LOGE("shader compile failed: %.*s", static_cast<int>(len), log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

} // namespace

bool VideoRenderer::init() {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, kVert);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, kFrag);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return false;
    }
    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);
    glLinkProgram(program_);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint linked = GL_FALSE;
    glGetProgramiv(program_, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE) {
        char log[1024];
        GLsizei len = 0;
        glGetProgramInfoLog(program_, sizeof(log), &len, log);
        LOGE("program link failed: %.*s", static_cast<int>(len), log);
        glDeleteProgram(program_);
        program_ = 0;
        return false;
    }
    u_tex_loc_ = glGetUniformLocation(program_, "uTex");

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                          reinterpret_cast<void*>(2 * sizeof(float)));
    glBindVertexArray(0);

    glGenTextures(1, &texture_);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    return true;
}

void VideoRenderer::shutdown() {
    if (texture_) glDeleteTextures(1, &texture_);
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
    if (program_) glDeleteProgram(program_);
    texture_ = vbo_ = vao_ = program_ = 0;
    texture_width_ = texture_height_ = 0;
    texture_pitch_ = 0;
    u_tex_loc_ = -1;
}

void VideoRenderer::upload(const VideoFrame& frame) {
    if (!frame.data || frame.width == 0 || frame.height == 0 || frame.pitch == 0) return;

    glBindTexture(GL_TEXTURE_2D, texture_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);

    const bool size_changed = frame.width != texture_width_ || frame.height != texture_height_;
    if (size_changed) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB565, static_cast<GLsizei>(frame.width),
                     static_cast<GLsizei>(frame.height), 0, GL_RGB,
                     GL_UNSIGNED_SHORT_5_6_5, nullptr);
        texture_width_ = frame.width;
        texture_height_ = frame.height;
    }

    const std::size_t row_bytes = static_cast<std::size_t>(frame.width) * 2;
    if (frame.pitch == row_bytes) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, static_cast<GLsizei>(frame.width),
                        static_cast<GLsizei>(frame.height), GL_RGB,
                        GL_UNSIGNED_SHORT_5_6_5, frame.data);
    } else {
        // Unusual pitch: repack one row at a time so GL gets tightly packed data.
        std::vector<uint8_t> row(row_bytes);
        const auto* src = static_cast<const uint8_t*>(frame.data);
        for (unsigned y = 0; y < frame.height; ++y) {
            std::memcpy(row.data(), src + static_cast<std::size_t>(y) * frame.pitch, row_bytes);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, static_cast<GLint>(y),
                            static_cast<GLsizei>(frame.width), 1, GL_RGB,
                            GL_UNSIGNED_SHORT_5_6_5, row.data());
        }
    }
}

void VideoRenderer::render(int surface_w, int surface_h, float target_aspect) {
    if (!program_ || !texture_ || texture_width_ == 0 || texture_height_ == 0 ||
        surface_w <= 0 || surface_h <= 0) {
        return;
    }
    if (target_aspect <= 0.0f) target_aspect = 4.0f / 3.0f;

    const float view_aspect = static_cast<float>(surface_w) / static_cast<float>(surface_h);
    float sx = 1.0f;
    float sy = 1.0f;
    if (view_aspect > target_aspect) {
        sx = target_aspect / view_aspect;
    } else {
        sy = view_aspect / target_aspect;
    }

    // v=0 is the top row of the core framebuffer, which maps to NDC +Y.
    const float verts[] = {
        -sx, -sy, 0.0f, 1.0f,
         sx, -sy, 1.0f, 1.0f,
        -sx,  sy, 0.0f, 0.0f,
         sx, -sy, 1.0f, 1.0f,
         sx,  sy, 1.0f, 0.0f,
        -sx,  sy, 0.0f, 0.0f,
    };

    glDisable(GL_BLEND);
    glUseProgram(program_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glUniform1i(u_tex_loc_, 0);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
}

} // namespace retro
