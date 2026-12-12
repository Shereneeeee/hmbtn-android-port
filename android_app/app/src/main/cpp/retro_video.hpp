#pragma once

#include <GLES3/gl3.h>
#include <cstddef>

#include "retro_core.hpp"

namespace retro {

/// Blits the RGB565 framebuffer produced by PCSX-ReARMed into a GLES3 texture.
class VideoRenderer {
public:
    bool init();
    void shutdown();

    /// Copies the latest core frame into the texture (the pointer is only
    /// valid until the next retro_run call).
    void upload(const VideoFrame& frame);

    /// Draws the current texture letterboxed to the supplied aspect ratio.
    void render(int surface_w, int surface_h, float target_aspect);

private:
    GLuint program_ = 0;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    GLuint texture_ = 0;
    GLint u_tex_loc_ = -1;
    unsigned texture_width_ = 0;
    unsigned texture_height_ = 0;
    std::size_t texture_pitch_ = 0;
};

} // namespace retro
