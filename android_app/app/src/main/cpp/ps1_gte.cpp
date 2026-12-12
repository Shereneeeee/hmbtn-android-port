#include "ps1_gte.hpp"

#include <algorithm>

namespace ps1 {

void Gte::reset() {
    *this = Gte{};
}

int32_t Gte::clamp_mac(int64_t val, int idx) {
    if (val > 0x7FFFFFFFFFFLL) flag |= (1u << (30 - idx));
    if (val < -0x80000000000LL) flag |= (1u << (27 - idx));
    return static_cast<int32_t>(val);
}

int16_t Gte::clamp_ir(int32_t val, int idx, bool lm) {
    const int32_t lo = lm ? 0 : -32768;
    const int32_t hi = 32767;
    if (val < lo) {
        flag |= (1u << (24 - idx));
        return static_cast<int16_t>(lo);
    }
    if (val > hi) {
        flag |= (1u << (24 - idx));
        return static_cast<int16_t>(hi);
    }
    return static_cast<int16_t>(val);
}

int16_t Gte::clamp_sxy(int32_t val, int bit) {
    if (val < -1024) {
        flag |= (1u << bit);
        return -1024;
    }
    if (val > 1023) {
        flag |= (1u << bit);
        return 1023;
    }
    return static_cast<int16_t>(val);
}

uint16_t Gte::clamp_sz(int64_t val) {
    if (val < 0) {
        flag |= (1u << 18);
        return 0;
    }
    if (val > 0xFFFF) {
        flag |= (1u << 18);
        return 0xFFFF;
    }
    return static_cast<uint16_t>(val);
}

uint8_t Gte::clamp_rgb(int32_t val, int shift_bit) {
    if (val < 0) {
        flag |= (1u << shift_bit);
        return 0;
    }
    if (val > 255) {
        flag |= (1u << shift_bit);
        return 255;
    }
    return static_cast<uint8_t>(val);
}

void Gte::push_sxy(int16_t sx, int16_t sy) {
    sxy_x[0] = sxy_x[1]; sxy_y[0] = sxy_y[1];
    sxy_x[1] = sxy_x[2]; sxy_y[1] = sxy_y[2];
    sxy_x[2] = sx;       sxy_y[2] = sy;
}

void Gte::push_sz(uint16_t z) {
    sz[0] = sz[1];
    sz[1] = sz[2];
    sz[2] = sz[3];
    sz[3] = z;
}

void Gte::push_rgb(uint8_t r, uint8_t g, uint8_t b, uint8_t c) {
    rgb[0] = rgb[1];
    rgb[1] = rgb[2];
    rgb[2] = static_cast<uint32_t>(r) | (static_cast<uint32_t>(g) << 8) |
             (static_cast<uint32_t>(b) << 16) | (static_cast<uint32_t>(c) << 24);
}

void Gte::rtps(uint8_t vec_idx, bool sf, bool lm) {
    flag = 0;
    const auto& v = (vec_idx == 0) ? v0 : ((vec_idx == 1) ? v1 : v2);
    const int shift = sf ? 12 : 0;

    for (int row = 0; row < 3; ++row) {
        int64_t acc = (static_cast<int64_t>(tr[row]) << 12) +
                      static_cast<int64_t>(rt[row * 3 + 0]) * v[0] +
                      static_cast<int64_t>(rt[row * 3 + 1]) * v[1] +
                      static_cast<int64_t>(rt[row * 3 + 2]) * v[2];
        mac[row] = clamp_mac(acc >> shift, row);
        ir[row] = clamp_ir(mac[row], row, lm);
    }

    const int64_t z_raw = (mac[2] >> (sf ? 0 : 12));
    const uint16_t z_clamped = clamp_sz(z_raw);
    push_sz(z_clamped);

    int64_t div_res = 0x1FFFF;
    if (z_clamped > (h / 2)) {
        div_res = (static_cast<int64_t>(h) << 16) / z_clamped;
        if (div_res > 0x1FFFF) div_res = 0x1FFFF;
    } else {
        flag |= (1u << 17);
    }

    const int64_t sx = (static_cast<int64_t>(ir[0]) * div_res + ofx) >> 16;
    const int64_t sy = (static_cast<int64_t>(ir[1]) * div_res + ofy) >> 16;
    push_sxy(clamp_sxy(static_cast<int32_t>(sx), 14),
             clamp_sxy(static_cast<int32_t>(sy), 13));

    const int64_t p = static_cast<int64_t>(dqa) * div_res + dqb;
    mac0 = static_cast<int32_t>(p);
    ir0 = static_cast<int16_t>(std::clamp<int64_t>(p >> 12, 0, 4096));
}

void Gte::rtpt(bool sf, bool lm) {
    rtps(0, sf, lm);
    rtps(1, sf, lm);
    rtps(2, sf, lm);
}

void Gte::nclip() {
    flag = 0;
    const int64_t res =
        static_cast<int64_t>(sxy_x[0]) * (sxy_y[1] - sxy_y[2]) +
        static_cast<int64_t>(sxy_x[1]) * (sxy_y[2] - sxy_y[0]) +
        static_cast<int64_t>(sxy_x[2]) * (sxy_y[0] - sxy_y[1]);
    mac0 = static_cast<int32_t>(res);
}

void Gte::avsz3() {
    flag = 0;
    const int64_t res = static_cast<int64_t>(zsf3) * (sz[1] + sz[2] + sz[3]);
    mac0 = static_cast<int32_t>(res);
    otz = clamp_sz(res >> 12);
}

void Gte::avsz4() {
    flag = 0;
    const int64_t res = static_cast<int64_t>(zsf4) * (sz[0] + sz[1] + sz[2] + sz[3]);
    mac0 = static_cast<int32_t>(res);
    otz = clamp_sz(res >> 12);
}

void Gte::mvmva(uint8_t mx, uint8_t vx, uint8_t tx, bool sf, bool lm) {
    flag = 0;
    const auto& m = (mx == 0) ? rt : ((mx == 1) ? l : lr);
    const std::array<int16_t, 3> v = (vx == 0) ? v0 : ((vx == 1) ? v1 : ((vx == 2) ? v2 : ir));
    const std::array<int32_t, 3> t = (tx == 0) ? tr : ((tx == 1) ? bk : ((tx == 2) ? fc : std::array<int32_t, 3>{0, 0, 0}));
    const int shift = sf ? 12 : 0;

    for (int row = 0; row < 3; ++row) {
        int64_t acc = (static_cast<int64_t>(t[row]) << 12) +
                      static_cast<int64_t>(m[row * 3 + 0]) * v[0] +
                      static_cast<int64_t>(m[row * 3 + 1]) * v[1] +
                      static_cast<int64_t>(m[row * 3 + 2]) * v[2];
        mac[row] = clamp_mac(acc >> shift, row);
        ir[row] = clamp_ir(mac[row], row, lm);
    }
}

void Gte::ncds(uint8_t vec_idx, bool sf, bool lm) {
    mvmva(1, vec_idx, 3, sf, lm); // L * V
    mvmva(2, 3, 1, sf, lm);       // BK + LR * IR
    const uint8_t r0 = static_cast<uint8_t>(rgbc & 0xFFu);
    const uint8_t g0 = static_cast<uint8_t>((rgbc >> 8) & 0xFFu);
    const uint8_t b0 = static_cast<uint8_t>((rgbc >> 16) & 0xFFu);
    const uint8_t c0 = static_cast<uint8_t>((rgbc >> 24) & 0xFFu);
    const std::array<uint8_t, 3> col{r0, g0, b0};
    const int shift = sf ? 12 : 0;

    std::array<uint8_t, 3> out{};
    for (int i = 0; i < 3; ++i) {
        const int64_t base = static_cast<int64_t>(col[i]) * ir[i];
        const int64_t interp = (static_cast<int64_t>(fc[i]) << 12) - (base << 4);
        const int32_t tmp = clamp_mac(interp >> shift, i);
        const int16_t ir_tmp = clamp_ir(tmp, i, false);
        const int64_t fin = (base << 4) + static_cast<int64_t>(ir0) * ir_tmp;
        mac[i] = clamp_mac(fin >> shift, i);
        ir[i] = clamp_ir(mac[i], i, lm);
        out[i] = clamp_rgb(mac[i] >> 4, 21 - i);
    }
    push_rgb(out[0], out[1], out[2], c0);
}

void Gte::ncdt(bool sf, bool lm) {
    ncds(0, sf, lm);
    ncds(1, sf, lm);
    ncds(2, sf, lm);
}

} // namespace ps1
