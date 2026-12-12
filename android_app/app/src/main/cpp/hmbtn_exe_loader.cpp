#include "hmbtn_exe_loader.hpp"

#include <cstring>

namespace hmbtn {

namespace {
inline uint16_t read_u16(const uint8_t* p) {
    uint16_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

inline uint32_t read_u32(const uint8_t* p) {
    uint32_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}
} // namespace

bool ExeLoader::load_main_exe(ps1::CdromAssets& cdrom, ps1::MemoryBus& mem, PsxExeHeader& out_hdr) {
    std::vector<uint8_t> exe_bytes;
    if (!cdrom.read_asset_all("disc/SLUS_011.15", exe_bytes) || exe_bytes.size() < 0x800) {
        return false;
    }
    if (std::memcmp(exe_bytes.data(), "PS-X EXE", 8) != 0) {
        return false;
    }

    out_hdr.pc = read_u32(exe_bytes.data() + 0x10);
    out_hdr.gp = read_u32(exe_bytes.data() + 0x14);
    out_hdr.t_addr = read_u32(exe_bytes.data() + 0x18);
    out_hdr.t_size = read_u32(exe_bytes.data() + 0x1C);
    out_hdr.sp = read_u32(exe_bytes.data() + 0x30);
    out_hdr.valid = true;

    const size_t payload_avail = exe_bytes.size() - 0x800;
    const size_t copy_len = std::min<size_t>(out_hdr.t_size, payload_avail);
    const uint32_t ram_off = out_hdr.t_addr & ps1::RAM_MASK;
    if (ram_off + copy_len <= ps1::RAM_SIZE) {
        std::memcpy(mem.ptr(out_hdr.t_addr), exe_bytes.data() + 0x800, copy_len);
    }
    return true;
}

bool ExeLoader::load_overlay_chunk(ps1::CdromAssets& cdrom, ps1::MemoryBus& mem, uint32_t chunk_index, uint32_t target_ram_addr) {
    std::vector<uint8_t> chunk;
    if (!cdrom.read_afile_chunk(chunk_index, chunk) || chunk.size() <= 4) {
        return false;
    }
    const uint32_t ram_off = target_ram_addr & ps1::RAM_MASK;
    const size_t copy_len = std::min<size_t>(chunk.size(), ps1::RAM_SIZE - ram_off);
    std::memcpy(mem.ptr(target_ram_addr), chunk.data(), copy_len);
    return true;
}

bool ExeLoader::upload_tim_to_vram(ps1::MemoryBus& mem, const uint8_t* tim_data, size_t len) {
    if (!tim_data || len < 20) return false;
    if (read_u32(tim_data) != 0x00000010u) return false;
    const uint32_t flags = read_u32(tim_data + 4);
    const bool has_clut = (flags & 0x08u) != 0;

    size_t pos = 8;
    if (has_clut) {
        if (pos + 12 > len) return false;
        const uint32_t bnum = read_u32(tim_data + pos);
        const uint16_t cx = read_u16(tim_data + pos + 4);
        const uint16_t cy = read_u16(tim_data + pos + 6);
        const uint16_t cw = read_u16(tim_data + pos + 8);
        const uint16_t ch = read_u16(tim_data + pos + 10);
        if (pos + bnum > len) return false;
        mem.upload_vram(cx, cy, cw, ch, reinterpret_cast<const uint16_t*>(tim_data + pos + 12));
        pos += bnum;
    }

    if (pos + 12 > len) return false;
    const uint32_t img_bnum = read_u32(tim_data + pos);
    const uint16_t ix = read_u16(tim_data + pos + 4);
    const uint16_t iy = read_u16(tim_data + pos + 6);
    const uint16_t iw = read_u16(tim_data + pos + 8);
    const uint16_t ih = read_u16(tim_data + pos + 10);
    if (pos + img_bnum > len) return false;
    mem.upload_vram(ix, iy, iw, ih, reinterpret_cast<const uint16_t*>(tim_data + pos + 12));
    return true;
}

} // namespace hmbtn
