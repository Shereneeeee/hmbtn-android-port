#pragma once

#include <GLES3/gl3.h>
#include <android/asset_manager.h>
#include <cstdint>

namespace ps1 {

struct RgbaTexture {
    GLuint tex_id = 0;
    uint32_t width = 0;
    uint32_t height = 0;
};

/// OpenGL ES 3.0 Unicode RGBA texture overlay for splash screen and title watermark.
class CreditOverlay {
public:
    bool init(AAssetManager* mgr);
    void shutdown();

    void render_splash(int surface_w, int surface_h, float alpha);
    void render_title_watermark(int surface_w, int surface_h, float alpha = 0.85f);
    void render_loading_bar(int surface_w, int surface_h, float progress);

private:
    GLuint program_ = 0;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    GLint u_res_loc_ = -1;
    GLint u_tex_loc_ = -1;
    GLint u_alpha_loc_ = -1;
    GLint u_tint_loc_ = -1;

    RgbaTexture splash_tex_{};
    RgbaTexture watermark_tex_{};
    RgbaTexture white_tex_{};

    bool load_rgba_asset(AAssetManager* mgr, const char* path, RgbaTexture& out);
    void draw_quad(const RgbaTexture& tex, int surface_w, int surface_h,
                   float x, float y, float w, float h, float alpha,
                   float tint_r = 1.0f, float tint_g = 1.0f, float tint_b = 1.0f);
};

} // namespace ps1
