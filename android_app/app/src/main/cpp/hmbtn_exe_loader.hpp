#pragma once

#include "ps1_cdrom_assets.hpp"
#include "ps1_memory.hpp"
#include <cstdint>
#include <vector>

namespace hmbtn {

struct PsxExeHeader {
    uint32_t pc = 0;
    uint32_t gp = 0;
    uint32_t t_addr = 0;
    uint32_t t_size = 0;
    uint32_t sp = 0;
    bool valid = false;
};

struct OverlayDescriptor {
    uint32_t chunk_index;
    uint32_t overlay_id;
    uint32_t ram_addr;
};

/// Loads SLUS_011.15 PS-X EXE, A_FILE.BIN overlays, and TIM textures into PS1 RAM/VRAM.
class ExeLoader {
public:
    bool load_main_exe(ps1::CdromAssets& cdrom, ps1::MemoryBus& mem, PsxExeHeader& out_hdr);
    bool load_overlay_chunk(ps1::CdromAssets& cdrom, ps1::MemoryBus& mem, uint32_t chunk_index, uint32_t target_ram_addr);
    bool upload_tim_to_vram(ps1::MemoryBus& mem, const uint8_t* tim_data, size_t len);
};

} // namespace hmbtn
