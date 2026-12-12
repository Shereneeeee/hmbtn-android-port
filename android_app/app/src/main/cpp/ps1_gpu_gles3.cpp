#include "ps1_gpu_gles3.hpp"

#include <android/log.h>
#include <algorithm>

#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "PS1GPU", __VA_ARGS__)

namespace ps1 {

namespace {

constexpr const char* kVertSrc = R"(#version 300 es
precision highp float;
precision highp int;

layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in uint aColor;
layout(location = 3) in uint aTexpage;
layout(location = 4) in uint aClut;
layout(location = 5) in uint aFlags;

uniform vec2 uRes;

out vec2 vUV;
out vec4 vColor;
flat out uint vTexpage;
flat out uint vClut;
flat out uint vFlags;

void main() {
    vec2 ndc = (aPos / uRes) * 2.0 - 1.0;
    ndc.y = -ndc.y;
    gl_Position = vec4(ndc, 0.0, 1.0);
    vUV = aUV;
    vColor = vec4(
        float(aColor & 0xFFu) / 128.0,
        float((aColor >> 8) & 0xFFu) / 128.0,
        float((aColor >> 16) & 0xFFu) / 128.0,
        1.0
    );
    vTexpage = aTexpage;
    vClut = aClut;
    vFlags = aFlags;
}
)";

constexpr const char* kFragSrc = R"(#version 300 es
precision highp float;
precision highp int;
precision highp usampler2D;

uniform usampler2D uVram;

in vec2 vUV;
in vec4 vColor;
flat in uint vTexpage;
flat in uint vClut;
flat in uint vFlags;

out vec4 fragColor;

vec4 unpackBGR555(uint c) {
    float r = float(c & 0x1Fu) / 31.0;
    float g = float((c >> 5) & 0x1Fu) / 31.0;
    float b = float((c >> 10) & 0x1Fu) / 31.0;
    return vec4(r, g, b, 1.0);
}

void main() {
    bool textured = (vFlags & 1u) != 0u;
    bool semi_trans = (vFlags & 2u) != 0u;

    if (!textured) {
        vec4 col = clamp(vColor * 0.5, 0.0, 1.0);
        col.a = semi_trans ? 0.5 : 1.0;
        fragColor = col;
        return;
    }

    uint depth = (vTexpage >> 7) & 3u;
    int page_x = int(vTexpage & 0xFu) * 64;
    int page_y = int((vTexpage >> 4) & 1u) * 256;
    int u = int(vUV.x) & 255;
    int v = int(vUV.y) & 255;

    uint texel = 0u;
    if (depth == 0u) {
        // 4-bit CLUT: 4 texels per 16-bit VRAM word
        int vx = (page_x + (u >> 2)) & 1023;
        int vy = (page_y + v) & 511;
        uint word = texelFetch(uVram, ivec2(vx, vy), 0).r;
        uint idx = (word >> ((u & 3) * 4)) & 0xFu;
        int cx = int(vClut & 0x3Fu) * 16 + int(idx);
        int cy = int((vClut >> 6) & 0x1FFu);
        texel = texelFetch(uVram, ivec2(cx & 1023, cy & 511), 0).r;
    } else if (depth == 1u) {
        // 8-bit CLUT: 2 texels per 16-bit VRAM word
        int vx = (page_x + (u >> 1)) & 1023;
        int vy = (page_y + v) & 511;
        uint word = texelFetch(uVram, ivec2(vx, vy), 0).r;
        uint idx = (word >> ((u & 1) * 8)) & 0xFFu;
        int cx = int(vClut & 0x3Fu) * 16 + int(idx);
        int cy = int((vClut >> 6) & 0x1FFu);
        texel = texelFetch(uVram, ivec2(cx & 1023, cy & 511), 0).r;
    } else {
        // 15-bit direct BGR555
        int vx = (page_x + u) & 1023;
        int vy = (page_y + v) & 511;
        texel = texelFetch(uVram, ivec2(vx, vy), 0).r;
    }

    if (texel == 0u) {
        discard;
    }

    bool stp = (texel & 0x8000u) != 0u;
    vec4 base = unpackBGR555(texel) * vColor;
    base = clamp(base, 0.0, 1.0);
    if (semi_trans && stp) {
        uint abr = (vTexpage >> 5) & 3u;
        base.a = (abr == 3u) ? 0.25 : ((abr == 0u) ? 0.5 : 1.0);
    } else {
        base.a = 1.0;
    }
    fragColor = base;
}
)";

GLuint compile_shader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        LOGE("Shader compile error: %s", log);
    }
    return s;
}

} // namespace

bool GpuGles3::init(int surface_w, int surface_h) {
    surface_w_ = surface_w;
    surface_h_ = surface_h;

    GLuint vs = compile_shader(GL_VERTEX_SHADER, kVertSrc);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, kFragSrc);
    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);
    glLinkProgram(program_);
    glDeleteShader(vs);
    glDeleteShader(fs);

    u_vram_loc_ = glGetUniformLocation(program_, "uVram");
    u_res_loc_ = glGetUniformLocation(program_, "uRes");

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(GpuVertex), reinterpret_cast<void*>(offsetof(GpuVertex, x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(GpuVertex), reinterpret_cast<void*>(offsetof(GpuVertex, u)));
    glEnableVertexAttribArray(2);
    glVertexAttribIPointer(2, 1, GL_UNSIGNED_INT, sizeof(GpuVertex), reinterpret_cast<void*>(offsetof(GpuVertex, color)));
    glEnableVertexAttribArray(3);
    glVertexAttribIPointer(3, 1, GL_UNSIGNED_INT, sizeof(GpuVertex), reinterpret_cast<void*>(offsetof(GpuVertex, texpage)));
    glEnableVertexAttribArray(4);
    glVertexAttribIPointer(4, 1, GL_UNSIGNED_INT, sizeof(GpuVertex), reinterpret_cast<void*>(offsetof(GpuVertex, clut)));
    glEnableVertexAttribArray(5);
    glVertexAttribIPointer(5, 1, GL_UNSIGNED_INT, sizeof(GpuVertex), reinterpret_cast<void*>(offsetof(GpuVertex, flags)));

    glGenTextures(1, &vram_tex_);
    glBindTexture(GL_TEXTURE_2D, vram_tex_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R16UI, VRAM_WIDTH, VRAM_HEIGHT, 0, GL_RED_INTEGER, GL_UNSIGNED_SHORT, nullptr);

    return program_ != 0;
}

void GpuGles3::shutdown() {
    if (vram_tex_) glDeleteTextures(1, &vram_tex_);
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
    if (program_) glDeleteProgram(program_);
    vram_tex_ = vbo_ = vao_ = program_ = 0;
}

void GpuGles3::resize(int surface_w, int surface_h) {
    surface_w_ = surface_w;
    surface_h_ = surface_h;
    glViewport(0, 0, surface_w_, surface_h_);
}

void GpuGles3::sync_vram(const MemoryBus& mem) {
    glBindTexture(GL_TEXTURE_2D, vram_tex_);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, VRAM_WIDTH, VRAM_HEIGHT, GL_RED_INTEGER, GL_UNSIGNED_SHORT, mem.vram.data());
}

void GpuGles3::begin_frame() {
    glViewport(0, 0, surface_w_, surface_h_);
    glClearColor(0.05f, 0.07f, 0.09f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    batch_.clear();
    current_blend_mode_ = -1;
}

void GpuGles3::apply_blend_mode(bool semi_transparent, uint8_t abr) {
    const int mode = semi_transparent ? static_cast<int>(abr & 3u) : -2;
    if (mode == current_blend_mode_) return;
    flush_batch();
    current_blend_mode_ = mode;

    if (!semi_transparent) {
        glDisable(GL_BLEND);
        return;
    }
    glEnable(GL_BLEND);
    switch (abr & 3u) {
        case 0: // 0.5B + 0.5F
            glBlendEquation(GL_FUNC_ADD);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            break;
        case 1: // 1.0B + 1.0F
            glBlendEquation(GL_FUNC_ADD);
            glBlendFunc(GL_ONE, GL_ONE);
            break;
        case 2: // 1.0B - 1.0F
            glBlendEquation(GL_FUNC_REVERSE_SUBTRACT);
            glBlendFunc(GL_ONE, GL_ONE);
            break;
        case 3: // 1.0B + 0.25F
            glBlendEquation(GL_FUNC_ADD);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            break;
    }
}

void GpuGles3::push_triangle(const GpuVertex& a, const GpuVertex& b, const GpuVertex& c) {
    batch_.push_back(a);
    batch_.push_back(b);
    batch_.push_back(c);
}

void GpuGles3::push_quad(const GpuVertex& a, const GpuVertex& b, const GpuVertex& c, const GpuVertex& d) {
    push_triangle(a, b, c);
    push_triangle(b, d, c);
}

void GpuGles3::draw_otag(const MemoryBus& mem, uint32_t ot_head_addr) {
    uint32_t addr = ot_head_addr & RAM_MASK;
    int safety = 0;
    while (addr != 0xFFFFFFu && safety++ < 65536) {
        const uint32_t tag = mem.read32(addr);
        const uint32_t next_addr = tag & 0x00FFFFFFu;
        const uint32_t word_count = (tag >> 24) & 0xFFu;
        if (word_count > 0) {
            std::vector<uint32_t> pkt(word_count);
            for (uint32_t i = 0; i < word_count; ++i) {
                pkt[i] = mem.read32(addr + 4u + i * 4u);
            }
            submit_gp0_packet(pkt.data(), word_count);
        }
        if (next_addr == 0xFFFFFFu || next_addr == addr) break;
        addr = next_addr;
    }
    flush_batch();
}

void GpuGles3::submit_gp0_packet(const uint32_t* words, uint32_t word_count) {
    if (!words || word_count == 0) return;
    const uint8_t cmd = static_cast<uint8_t>(words[0] >> 24);
    const bool semi = (cmd & 0x02u) != 0;
    const bool textured = (cmd & 0x04u) != 0;
    const bool quad = (cmd & 0x08u) != 0;
    const bool gouraud = (cmd & 0x10u) != 0;

    if (cmd == 0xE1u) {
        active_texpage_ = static_cast<uint16_t>(words[0] & 0xFFFFu);
        return;
    }

    auto unpack_xy = [](uint32_t w, float& x, float& y) {
        x = static_cast<float>(static_cast<int16_t>(w & 0xFFFFu));
        y = static_cast<float>(static_cast<int16_t>(w >> 16));
    };

    if (cmd >= 0x20u && cmd <= 0x3Eu) {
        const uint32_t verts = quad ? 4u : 3u;
        uint32_t idx = 0;
        uint32_t base_col = words[idx++] & 0x00FFFFFFu;
        uint32_t clut = 0;
        uint32_t texpage = active_texpage_;
        GpuVertex v[4]{};

        for (uint32_t i = 0; i < verts && idx < word_count; ++i) {
            uint32_t col = (gouraud && i > 0) ? (words[idx++] & 0x00FFFFFFu) : base_col;
            if (idx >= word_count) break;
            unpack_xy(words[idx++], v[i].x, v[i].y);
            if (textured && idx < word_count) {
                const uint32_t uv_word = words[idx++];
                v[i].u = static_cast<float>(uv_word & 0xFFu);
                v[i].v = static_cast<float>((uv_word >> 8) & 0xFFu);
                if (i == 0) clut = (uv_word >> 16) & 0xFFFFu;
                if (i == 1) texpage = (uv_word >> 16) & 0xFFFFu;
            }
            v[i].color = col;
            v[i].flags = (textured ? 1u : 0u) | (semi ? 2u : 0u);
        }
        for (uint32_t i = 0; i < verts; ++i) {
            v[i].clut = clut;
            v[i].texpage = texpage;
        }
        apply_blend_mode(semi, static_cast<uint8_t>((texpage >> 5) & 3u));
        if (quad) push_quad(v[0], v[1], v[2], v[3]);
        else push_triangle(v[0], v[1], v[2]);
    } else if (cmd >= 0x60u && cmd <= 0x7Fu && word_count >= 2) {
        // Rectangles / Sprites
        uint32_t idx = 0;
        const uint32_t col = words[idx++] & 0x00FFFFFFu;
        float x = 0, y = 0;
        unpack_xy(words[idx++], x, y);

        float u = 0, v = 0;
        uint32_t clut = 0;
        if (textured && idx < word_count) {
            const uint32_t uv = words[idx++];
            u = static_cast<float>(uv & 0xFFu);
            v = static_cast<float>((uv >> 8) & 0xFFu);
            clut = (uv >> 16) & 0xFFFFu;
        }
        float w = 8, h = 8;
        const uint8_t size_code = (cmd >> 3) & 3u;
        if (size_code == 0 && idx < word_count) {
            unpack_xy(words[idx++], w, h);
        } else if (size_code == 1) { w = h = 1.0f; }
        else if (size_code == 2) { w = h = 8.0f; }
        else if (size_code == 3) { w = h = 16.0f; }

        const uint32_t flags = (textured ? 1u : 0u) | (semi ? 2u : 0u);
        apply_blend_mode(semi, static_cast<uint8_t>((active_texpage_ >> 5) & 3u));
        GpuVertex v0{x, y, u, v, col, active_texpage_, clut, flags};
        GpuVertex v1{x + w, y, u + w, v, col, active_texpage_, clut, flags};
        GpuVertex v2{x, y + h, u, v + h, col, active_texpage_, clut, flags};
        GpuVertex v3{x + w, y + h, u + w, v + h, col, active_texpage_, clut, flags};
        push_quad(v0, v1, v2, v3);
    }
}

void GpuGles3::flush_batch() {
    if (batch_.empty()) return;
    glUseProgram(program_);
    glUniform2f(u_res_loc_, 320.0f, 240.0f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, vram_tex_);
    glUniform1i(u_vram_loc_, 0);

    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(batch_.size() * sizeof(GpuVertex)), batch_.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch_.size()));
    batch_.clear();
}

void GpuGles3::present_vram_region(uint16_t disp_x, uint16_t disp_y, uint16_t disp_w, uint16_t disp_h) {
    const uint32_t texpage = ((disp_x / 64u) & 0xFu) | (((disp_y / 256u) & 1u) << 4) | (2u << 7);
    const float u0 = static_cast<float>(disp_x & 63u);
    const float v0 = static_cast<float>(disp_y & 255u);
    const float fw = static_cast<float>(disp_w);
    const float fh = static_cast<float>(disp_h);
    apply_blend_mode(false, 0);
    GpuVertex a{0, 0, u0, v0, 0x808080u, texpage, 0, 1u};
    GpuVertex b{320.0f, 0, u0 + fw, v0, 0x808080u, texpage, 0, 1u};
    GpuVertex c{0, 240.0f, u0, v0 + fh, 0x808080u, texpage, 0, 1u};
    GpuVertex d{320.0f, 240.0f, u0 + fw, v0 + fh, 0x808080u, texpage, 0, 1u};
    push_quad(a, b, c, d);
    flush_batch();
}

} // namespace ps1
