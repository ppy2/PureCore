// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// PureCore DSD wire packing helpers.
//
// ASIO DSD is exposed as ASIOSTDSDInt8LSB1: one byte holds 8 consecutive
// 1-bit samples, bit 0 is the earliest sample in time. The PureCore gadget's
// RAW_DATA (alt setting 2) stream expects MSB-first DSD bytes, four bytes per
// 32-bit subslot, interleaved L/R: [L B0..B3][R B0..B3] per 32-bit word pair.
// Each ASIO byte therefore needs bit reversal; byte order stays chronological.

#include <cstdint>

static inline uint8_t PcReverseBits8(uint8_t v)
{
    v = (uint8_t)((v >> 4) | (v << 4));
    v = (uint8_t)(((v & 0xCC) >> 2) | ((v & 0x33) << 2));
    v = (uint8_t)(((v & 0xAA) >> 1) | ((v & 0x55) << 1));
    return v;
}

static inline void PcPackDsdStereoWord(const uint8_t *l4, const uint8_t *r4, uint8_t out[8])
{
    for (int k = 0; k < 4; ++k) {
        out[k] = PcReverseBits8(l4[k]);
        out[4 + k] = PcReverseBits8(r4[k]);
    }
}
