#pragma once

#include <array>
#include <cstdint>

namespace ps1 {

/// PS1 COP2 Geometry Transformation Engine (GTE) fixed-point unit.
class Gte {
public:
    // Data registers (COP2 R0..R31)
    std::array<int16_t, 3> v0{};
    std::array<int16_t, 3> v1{};
    std::array<int16_t, 3> v2{};
    uint32_t rgbc = 0;
    uint16_t otz = 0;
    int16_t ir0 = 0;
    std::array<int16_t, 3> ir{}; // IR1..IR3
    std::array<int32_t, 4> sxy_x{}; // SXY0..SXY2 + SXYP
    std::array<int32_t, 4> sxy_y{};
    std::array<uint16_t, 4> sz{};   // SZ0..SZ3
    std::array<uint32_t, 3> rgb{};  // RGB0..RGB2
    int32_t mac0 = 0;
    std::array<int32_t, 3> mac{};   // MAC1..MAC3
    uint16_t lzcs = 0;
    uint16_t lzcr = 0;

    // Control registers (COP2 C0..C31)
    std::array<int16_t, 9> rt{};    // Rotation matrix 3x3 (1.3.12)
    std::array<int32_t, 3> tr{};    // Translation TRX, TRY, TRZ
    std::array<int16_t, 9> l{};     // Light matrix
    std::array<int32_t, 3> bk{};    // Background color RBK, GBK, BKB
    std::array<int16_t, 9> lr{};    // Light color matrix
    std::array<int32_t, 3> fc{};    // Far color RFC, GFC, BFC
    int32_t ofx = 0;
    int32_t ofy = 0;
    uint16_t h = 0;
    int16_t dqa = 0;
    int32_t dqb = 0;
    int16_t zsf3 = 0;
    int16_t zsf4 = 0;
    uint32_t flag = 0;

    void reset();

    void rtps(uint8_t vec_idx = 0, bool sf = true, bool lm = false);
    void rtpt(bool sf = true, bool lm = false);
    void nclip();
    void avsz3();
    void avsz4();
    void mvmva(uint8_t mx, uint8_t vx, uint8_t tx, bool sf = true, bool lm = false);
    void ncds(uint8_t vec_idx = 0, bool sf = true, bool lm = false);
    void ncdt(bool sf = true, bool lm = false);

private:
    int32_t clamp_mac(int64_t val, int idx);
    int16_t clamp_ir(int32_t val, int idx, bool lm);
    int16_t clamp_sxy(int32_t val, int bit);
    uint16_t clamp_sz(int64_t val);
    uint8_t clamp_rgb(int32_t val, int shift_bit);
    void push_sxy(int16_t sx, int16_t sy);
    void push_sz(uint16_t z);
    void push_rgb(uint8_t r, uint8_t g, uint8_t b, uint8_t c);
};

} // namespace ps1
