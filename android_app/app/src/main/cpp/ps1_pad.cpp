#include "ps1_pad.hpp"

namespace ps1 {

void PadState::set_touch_mask(uint16_t active_low_mask) {
    touch_mask_ = active_low_mask;
}

void PadState::set_gamepad_button(PadButton btn, bool pressed) {
    if (pressed) {
        gamepad_mask_ &= static_cast<uint16_t>(~btn);
    } else {
        gamepad_mask_ |= static_cast<uint16_t>(btn);
    }
}

void PadState::set_analog_left(uint8_t x, uint8_t y) {
    lx_ = x;
    ly_ = y;
}

uint16_t PadState::read_buttons() const {
    return static_cast<uint16_t>(touch_mask_ & gamepad_mask_);
}

} // namespace ps1
