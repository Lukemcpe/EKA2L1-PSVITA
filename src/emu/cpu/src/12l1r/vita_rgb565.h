// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace eka2l1::arm::r12l1::rgb565 {
    // ARM state, little endian: R0 = src, R4 = dst, LR = src_end.
    // Match the entire loop, including register allocation, CMP and back edge.
    constexpr std::uint32_t pattern[] = {
        0xE1D010B0u, 0xE2800002u, 0xE2012B3Eu, 0xE1A02422u,
        0xE2013A0Eu, 0xE18226A3u, 0xE2013E7Eu, 0xE1A031A3u,
        0xE201CC06u, 0xE18334ACu, 0xE1A0CD81u, 0xE1A0CC2Cu,
        0xE201101Cu, 0xE1A02802u, 0xE1822403u, 0xE18C1121u,
        0xE1821001u, 0xE150000Eu, 0xE4841004u, 0x1AFFFFEBu
    };
    constexpr unsigned cost = sizeof(pattern) / sizeof(pattern[0]);

    template <class Op>
    bool matches(const Op *ops, unsigned count) {
        if (count != cost) return false;
        for (unsigned i = 0; i < cost; ++i)
            if (ops[i].word != pattern[i]) return false;
        return true;
    }

    inline std::uint32_t expand(unsigned p) {
        const unsigned r = p >> 11, g = (p >> 5) & 63u, b = p & 31u;
        return (((r << 3) | (r >> 2)) << 16) |
            (((g << 2) | (g >> 4)) << 8) | (b << 3) | (b >> 2);
    }

    inline void convert(const std::uint8_t *src, std::uint8_t *dst, unsigned n) {
#if defined(__ARM_NEON)
        for (; n >= 8; n -= 8, src += 16, dst += 32) {
            const uint16x8_t v = vreinterpretq_u16_u8(vld1q_u8(src));
            const uint8x8_t r = vmovn_u16(vshrq_n_u16(v, 11));
            const uint8x8_t g = vand_u8(vshrn_n_u16(v, 5), vdup_n_u8(63));
            const uint8x8_t b = vand_u8(vmovn_u16(v), vdup_n_u8(31));
            uint8x8x4_t out;
            out.val[0] = vorr_u8(vshl_n_u8(b, 3), vshr_n_u8(b, 2));
            out.val[1] = vorr_u8(vshl_n_u8(g, 2), vshr_n_u8(g, 4));
            out.val[2] = vorr_u8(vshl_n_u8(r, 3), vshr_n_u8(r, 2));
            out.val[3] = vdup_n_u8(0);
            vst4_u8(dst, out);
        }
#endif
        for (; n; --n, src += 2, dst += 4) {
            const auto pixel = expand(src[0] | (unsigned(src[1]) << 8));
            std::memcpy(dst, &pixel, 4);
        }
    }

    // Run only whole iterations before a normal dispatch. Leave both the
    // budget boundary and the final branch to the original translated code.
    template<class State, class Tlb>
    unsigned advance(State &state, const Tlb &tlb) {
        auto &r = state.gprs_;
        if (state.should_break_ || state.ticks_left_ <= static_cast<int>(cost) ||
            (state.cpsr_ & 0x220u) || tlb.page_bits != 12 || tlb.page_mask != 4095 ||
            (r[0] & 1) || (r[4] & 3) || (r[14] & 1) || r[14] <= r[0])
            return 0;

        const unsigned pixels = (r[14] - r[0]) / 2;
        if (pixels > (0xFFFFFFFFu - r[4]) / 4 ||
            (r[0] < r[4] + 4 * pixels && r[4] < r[14])) return 0;

        const unsigned limit = std::min(pixels - 1, unsigned(state.ticks_left_ - 1) / cost);
        constexpr unsigned mask = sizeof(tlb.entries) / sizeof(tlb.entries[0]) - 1;
        unsigned done = 0;
        std::uint32_t last = 0;
        while (done < limit) {
            const auto &from = tlb.entries[(r[0] >> 12) & mask];
            const auto &to = tlb.entries[(r[4] >> 12) & mask];
            if (from.read_addr != (r[0] & ~4095u) || to.write_addr != (r[4] & ~4095u) ||
                !from.host_base || !to.host_base || from.host_base == to.host_base)
                break;
            const unsigned si = r[0] & 4095u, di = r[4] & 4095u;
            const unsigned n = std::min({limit - done, (4096u - si) / 2, (4096u - di) / 4});
            const auto *src = from.host_base + si;
            auto *dst = to.host_base + di;
            const auto sa = reinterpret_cast<std::uintptr_t>(src);
            const auto da = reinterpret_cast<std::uintptr_t>(dst);
            if (sa <= da ? da - sa < 2 * n : sa - da < 4 * n) break;
            last = expand(src[2*n - 2] | (unsigned(src[2*n - 1]) << 8));
            convert(src, dst, n);
            r[0] += 2*n;
            r[4] += 4*n;
            done += n;
        }
        if (!done) return 0;
        r[1] = last;
        r[2] = last & 0xFFFF00u;
        r[3] = (last >> 8) & 255u;
        r[12] = last & 248u;
        // CMP R0, LR. R0 is strictly below LR, so C and Z are both clear.
        const auto diff = r[0] - r[14];
        const auto overflow = (r[0] ^ r[14]) & (r[0] ^ diff) & 0x80000000u;
        state.cpsr_ = (state.cpsr_ & 0x0FFFFFFFu) | (diff & 0x80000000u) | (overflow >> 3);
        state.ticks_left_ -= static_cast<int>(done * cost);
        return done;
    }
}
