#pragma once

#include <array>
#include <cstdint>
#include <cstring>

namespace ps1 {

constexpr uint32_t RAM_SIZE = 2 * 1024 * 1024;
constexpr uint32_t RAM_MASK = RAM_SIZE - 1;
constexpr uint32_t SCRATCHPAD_SIZE = 1024;
constexpr uint32_t VRAM_WIDTH = 1024;
constexpr uint32_t VRAM_HEIGHT = 512;

/// Holds PS1 2MB Main RAM, 1KB Scratchpad, and 1MB 16-bit VRAM (1024x512).
struct MemoryBus {
    std::array<uint8_t, RAM_SIZE> ram{};
    std::array<uint8_t, SCRATCHPAD_SIZE> scratchpad{};
    std::array<uint16_t, VRAM_WIDTH * VRAM_HEIGHT> vram{};

    void reset();

    [[nodiscard]] uint8_t* ptr(uint32_t vaddr);
    [[nodiscard]] const uint8_t* ptr(uint32_t vaddr) const;

    [[nodiscard]] uint8_t read8(uint32_t vaddr) const;
    [[nodiscard]] uint16_t read16(uint32_t vaddr) const;
    [[nodiscard]] uint32_t read32(uint32_t vaddr) const;

    void write8(uint32_t vaddr, uint8_t val);
    void write16(uint32_t vaddr, uint16_t val);
    void write32(uint32_t vaddr, uint32_t val);

    void upload_vram(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t* src);
    void read_vram(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t* dst) const;
};

} // namespace ps1
