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

enum class OverlayAction {
    None = 0,
    QuickSave,
    QuickLoad,
    ImportSaveFile,
    ExportSaveFiles,
    CycleSpeed,
    ToggleFreezeTime,
    CheatMaxGold,
    CheatMaxStamina,
    CheatMaxLumber,
    CheatMaxTools,
    CheatSunnyWeather,
    CheatMaxHearts,
    RepairMemcard,
    DumpRam,
    HideDevMode,
};

struct TouchButtonRect {
    PadButton btn = PAD_START;
    float cx = 0.0f;
    float cy = 0.0f;
    float rx = 0.0f;
    float ry = 0.0f;
    TouchIcon icon = TouchIcon::Start;
    bool pressed = false;
};

struct HudActionRect {
    OverlayAction action = OverlayAction::None;
    const char* label = "";
    float cx = 0.0f;
    float cy = 0.0f;
    float rx = 0.0f;
    float ry = 0.0f;
};

class TouchOverlay {
public:
    bool init();
    void shutdown();

    void set_viewport(int surface_w, int surface_h);
    void handle_pointer_down(int pointer_id, float norm_x, float norm_y);
    void handle_pointer_move(int pointer_id, float norm_x, float norm_y);
    void handle_pointer_up(int pointer_id);
    void clear_all();

    [[nodiscard]] OverlayAction poll_action();
    void set_toast(const std::string& msg, double duration_sec = 2.6);
    void set_telemetry(double fps, unsigned long long frame_count, int speed_mult, bool freeze_time);

    [[nodiscard]] uint16_t pad_mask() const;
    [[nodiscard]] uint8_t analog_x() const { return analog_x_; }
    [[nodiscard]] uint8_t analog_y() const { return analog_y_; }
    [[nodiscard]] bool dev_mode() const { return dev_mode_; }
    void render(int surface_w, int surface_h);

    void render_status_line(int surface_w, int surface_h, const std::string& text,
                            float center_y_frac, float alpha);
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
    std::vector<HudActionRect> active_hud_items_;
    float aspect_ = 16.0f / 9.0f;

    int analog_pointer_id_ = -1;
    float analog_home_cx_ = 0.125f;
    float analog_home_cy_ = 0.745f;
    float analog_base_cx_ = 0.125f;
    float analog_base_cy_ = 0.745f;
    float analog_radius_h_ = 0.112f;
    float analog_norm_dx_ = 0.0f;
    float analog_norm_dy_ = 0.0f;
    uint8_t analog_x_ = 0x80u;
    uint8_t analog_y_ = 0x80u;
    uint16_t analog_dpad_bits_ = 0u;

    bool save_panel_open_ = false;
    OverlayAction pending_confirm_action_ = OverlayAction::None;
    bool dev_mode_ = false;
    int watermark_tap_count_ = 0;
    double watermark_first_tap_ = 0.0;
    bool dev_panel_open_ = false;
    int speed_mult_ = 1;
    bool freeze_time_ = false;
    double fps_ = 60.0;
    unsigned long long frame_count_ = 0;
    OverlayAction pending_action_ = OverlayAction::None;

    std::string toast_text_;
    double toast_until_ = 0.0;

    GLuint program_ = 0;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    GLint u_res_loc_ = -1;
    std::vector<float> vertices_;

    void recompute_pressed();
    void update_analog_from_pointer(float norm_x, float norm_y);
    void reset_analog();
    [[nodiscard]] bool is_in_analog_zone(float norm_x, float norm_y) const;
    [[nodiscard]] bool hit_test(const TouchButtonRect& button, float norm_x,
                                float norm_y) const;
    [[nodiscard]] bool hit_test_box(float cx, float cy, float rx, float ry,
                                    float norm_x, float norm_y) const;
    bool try_handle_hud_tap(float norm_x, float norm_y);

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
    void add_wood_plaque(float x0, float y0, float x1, float y1, float border_t,
                         bool pressed, float alpha);
    void add_text(float cx, float cy, float pixel, const char* text, float r, float g,
                  float b, float a);

    void draw_analog_stick(int surface_w, int surface_h);
    void draw_face_medallion(int surface_w, int surface_h);
    void draw_button(const TouchButtonRect& button, int surface_w, int surface_h);
    void draw_hud_and_panels(int surface_w, int surface_h);
    void draw_vertices(int surface_w, int surface_h);
};

} // namespace ps1
