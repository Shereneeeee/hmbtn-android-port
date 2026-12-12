#include "ps1_memory.hpp"

namespace ps1 {

namespace {
inline bool is_scratchpad(uint32_t vaddr) {
    const uint32_t p = vaddr & 0x1FFFFFFFu;
    return p >= 0x1F800000u && p < 0x1F800400u;
}
} // namespace

void MemoryBus::reset() {
    ram.fill(0);
    scratchpad.fill(0);
    vram.fill(0);
}

uint8_t* MemoryBus::ptr(uint32_t vaddr) {
    if (is_scratchpad(vaddr)) {
        return &scratchpad[vaddr & (SCRATCHPAD_SIZE - 1)];
    }
    return &ram[vaddr & RAM_MASK];
}

const uint8_t* MemoryBus::ptr(uint32_t vaddr) const {
    if (is_scratchpad(vaddr)) {
        return &scratchpad[vaddr & (SCRATCHPAD_SIZE - 1)];
    }
    return &ram[vaddr & RAM_MASK];
}

uint8_t MemoryBus::read8(uint32_t vaddr) const {
    return *ptr(vaddr);
}

uint16_t MemoryBus::read16(uint32_t vaddr) const {
    uint16_t val = 0;
    std::memcpy(&val, ptr(vaddr), sizeof(val));
    return val;
}

uint32_t MemoryBus::read32(uint32_t vaddr) const {
    uint32_t val = 0;
    std::memcpy(&val, ptr(vaddr), sizeof(val));
    return val;
}

void MemoryBus::write8(uint32_t vaddr, uint8_t val) {
    *ptr(vaddr) = val;
}

void MemoryBus::write16(uint32_t vaddr, uint16_t val) {
    std::memcpy(ptr(vaddr), &val, sizeof(val));
}

void MemoryBus::write32(uint32_t vaddr, uint32_t val) {
    std::memcpy(ptr(vaddr), &val, sizeof(val));
}

void MemoryBus::upload_vram(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t* src) {
    for (uint16_t row = 0; row < h; ++row) {
        const uint32_t vy = (y + row) & 511u;
        for (uint16_t col = 0; col < w; ++col) {
            const uint32_t vx = (x + col) & 1023u;
            vram[vy * VRAM_WIDTH + vx] = src[row * w + col];
        }
    }
}

void MemoryBus::read_vram(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t* dst) const {
    for (uint16_t row = 0; row < h; ++row) {
        const uint32_t vy = (y + row) & 511u;
        for (uint16_t col = 0; col < w; ++col) {
            const uint32_t vx = (x + col) & 1023u;
            dst[row * w + col] = vram[vy * VRAM_WIDTH + vx];
        }
    }
}

} // namespace ps1
