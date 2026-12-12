#pragma once

#include <cstdint>

namespace ps1 {

/// Standard 16-bit active-low PS1 controller bitmask (0 = pressed, 1 = released).
enum PadButton : uint16_t {
    PAD_SELECT   = 1u << 0,
    PAD_L3       = 1u << 1,
    PAD_R3       = 1u << 2,
    PAD_START    = 1u << 3,
    PAD_UP       = 1u << 4,
    PAD_RIGHT    = 1u << 5,
    PAD_DOWN     = 1u << 6,
    PAD_LEFT     = 1u << 7,
    PAD_L2       = 1u << 8,
    PAD_R2       = 1u << 9,
    PAD_L1       = 1u << 10,
    PAD_R1       = 1u << 11,
    PAD_TRIANGLE = 1u << 12,
    PAD_CIRCLE   = 1u << 13,
    PAD_CROSS    = 1u << 14,
    PAD_SQUARE   = 1u << 15,
};

class PadState {
public:
    void set_touch_mask(uint16_t active_low_mask);
    void set_gamepad_button(PadButton btn, bool pressed);
    void set_analog_left(uint8_t x, uint8_t y);

    [[nodiscard]] uint16_t read_buttons() const;
    [[nodiscard]] uint8_t left_x() const { return lx_; }
    [[nodiscard]] uint8_t left_y() const { return ly_; }

private:
    uint16_t touch_mask_ = 0xFFFFu;
    uint16_t gamepad_mask_ = 0xFFFFu;
    uint8_t lx_ = 0x80u;
    uint8_t ly_ = 0x80u;
};

} // namespace ps1
