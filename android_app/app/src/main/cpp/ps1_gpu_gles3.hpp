#pragma once

#include "ps1_memory.hpp"
#include <GLES3/gl3.h>
#include <cstdint>
#include <vector>

namespace ps1 {

struct GpuVertex {
    float x, y;
    float u, v;
    uint32_t color;
    uint32_t texpage; // bit 7-8: depth (0=4bpp, 1=8bpp, 2=15bpp), bit 5-6: blend mode, bit 0-3: tx, bit 4: ty
    uint32_t clut;    // bit 0-5: cx/16, bit 6-14: cy
    uint32_t flags;   // bit 0: textured, bit 1: semi-transparent
};

/// OpenGL ES 3.0 PS1 GPU renderer with 1024x512 R16UI VRAM, CLUT lookup, and STP blending.
class GpuGles3 {
public:
    bool init(int surface_w, int surface_h);
    void shutdown();
    void resize(int surface_w, int surface_h);

    void sync_vram(const MemoryBus& mem);
    void begin_frame();
    void draw_otag(const MemoryBus& mem, uint32_t ot_head_addr);
    void submit_gp0_packet(const uint32_t* words, uint32_t word_count);
    void flush_batch();
    void present_vram_region(uint16_t disp_x, uint16_t disp_y, uint16_t disp_w, uint16_t disp_h);

    [[nodiscard]] int surface_width() const { return surface_w_; }
    [[nodiscard]] int surface_height() const { return surface_h_; }

private:
    GLuint program_ = 0;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    GLuint vram_tex_ = 0;
    GLint u_vram_loc_ = -1;
    GLint u_res_loc_ = -1;

    int surface_w_ = 1280;
    int surface_h_ = 720;
    uint16_t active_texpage_ = 0;
    int current_blend_mode_ = -1;
    std::vector<GpuVertex> batch_;

    void apply_blend_mode(bool semi_transparent, uint8_t abr);
    void push_triangle(const GpuVertex& a, const GpuVertex& b, const GpuVertex& c);
    void push_quad(const GpuVertex& a, const GpuVertex& b, const GpuVertex& c, const GpuVertex& d);
};

} // namespace ps1
