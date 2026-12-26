// SPDX-License-Identifier: GPL-2.0-or-later
// c++ -std=c++17 -O2 vita/tools/test-rgb565.cpp -o /tmp/check565 && /tmp/check565
#include "../../src/emu/cpu/src/12l1r/vita_rgb565.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>

namespace rgb = eka2l1::arm::r12l1::rgb565;
using u32 = std::uint32_t;
using byte = std::uint8_t;

struct State {
    u32 gprs_[16]{}, cpsr_ = 0xF8000010u, should_break_ = 0;
    int ticks_left_ = 45000;
};
struct Entry {
    u32 read_addr = ~0u, write_addr = ~0u;
    byte *host_base = nullptr;
};
struct Tlb {
    unsigned page_bits = 12, page_mask = 4095;
    Entry entries[16];
};

// Scalar specification derived from the guest shifts, including scratch GPRs.
static void step(State &s, u32 p) {
    auto &r = s.gprs_;
    r[0] += 2;
    r[2] = ((p & 0xf800) >> 8) | ((p & 0xe000) >> 13);
    r[3] = ((p & 0x07e0) >> 3) | ((p & 0x0600) >> 9);
    r[12] = (p << 27) >> 24;
    r[2] = (r[2] << 16) | (r[3] << 8);
    r[1] = r[2] | r[12] | ((p & 0x1c) >> 2);
    const std::int64_t delta = std::int64_t(std::int32_t(r[0])) - std::int32_t(r[14]);
    s.cpsr_ = (s.cpsr_ & 0x0fffffffu) | ((r[0] - r[14]) & 0x80000000u)
        | (r[0] >= r[14] ? 0x20000000u : 0) | (r[0] == r[14] ? 0x40000000u : 0)
        | ((delta < INT32_MIN || delta > INT32_MAX) ? 0x10000000u : 0);
    r[4] += 4;
    s.ticks_left_ -= 20;
}

int main() {
    struct Op { unsigned word; } ops[rgb::cost];
    for (unsigned i = 0; i < rgb::cost; ++i) ops[i].word = rgb::pattern[i];
    assert(rgb::matches(ops, 20) && !rgb::matches(ops, 19));
    for (auto &op : ops) {
        op.word ^= 1;
        assert(!rgb::matches(ops, 20));
        op.word ^= 1;
    }
    std::vector<byte> in(65536*2), out(65536*4);
    for (unsigned i = 0; i < 65536; ++i) {
        in[i*2] = byte(i);
        in[i*2+1] = byte(i >> 8);
    }
    rgb::convert(in.data(), out.data(), 65536);
    for (unsigned i = 0; i < 65536; ++i) {
        State ref;
        step(ref, i);
        u32 word;
        std::memcpy(&word, out.data()+4*i, 4);
        assert(word == ref.gprs_[1]);
    }

    std::mt19937 rng(110);
    std::array<byte, 4*4096> src{}, dst{}, expected{};
    for (auto &b : src) b = byte(rng());
    for (unsigned trial = 0; trial < 3000; ++trial) {
        const u32 src_base = trial % 2 ? 0x7ffff000 : 0x1000;
        const u32 dst_base = 0x9000;
        Tlb tlb;
        for (unsigned page=0; page<4; ++page) {
            const unsigned i = page*4096;
            tlb.entries[((src_base+i)>>12)&15] = {src_base+i, ~0u, src.data()+i};
            tlb.entries[9+page] = {~0u, dst_base+i, dst.data()+i};
        }
        State s;
        for (auto &reg : s.gprs_) reg = rng();
        const unsigned si = (rng()%2048)*2, di = (rng()%1024)*4;
        const unsigned pixels = 1 + rng()%3000;
        s.gprs_[0] = src_base + si;
        s.gprs_[4] = dst_base + di;
        s.gprs_[14] = s.gprs_[0] + pixels*2;
        s.ticks_left_ = 1 + rng()%65000;
        unsigned want = std::min(pixels-1, unsigned(s.ticks_left_-1)/20);
        switch (trial%13) {
        case 0: s.gprs_[0]++; want=0; break;
        case 1: s.gprs_[4] = s.gprs_[0] & ~3u; want=0; break;
        case 2: s.cpsr_|=32; want=0; break;
        case 3: s.should_break_=1; want=0; break;
        case 4: tlb.entries[9].write_addr=~0u; want=0; break;
        case 5: tlb.entries[(src_base>>12)&15].read_addr=~0u; want=0; break;
        case 6: tlb.entries[10].host_base=nullptr; want=std::min(want,(4096-di)/4); break;
        case 7: s.gprs_[4]=0xfffffffcu; want=0; break;
        case 8: s.ticks_left_=20; want=0; break;
        case 9: tlb.entries[9].host_base=src.data(); want=0; break;
        }
        dst.fill(0xaa);
        expected=dst;
        auto ref = s;
        for (unsigned i=0; i<want; ++i) {
            step(ref, src[si+2*i] | (unsigned(src[si+2*i+1])<<8));
            std::memcpy(expected.data()+di+4*i, &ref.gprs_[1], 4);
        }
        assert(rgb::advance(s,tlb)==want);
        assert(std::equal(std::begin(s.gprs_),std::end(s.gprs_),std::begin(ref.gprs_)));
        assert(s.cpsr_==ref.cpsr_ && s.ticks_left_==ref.ticks_left_);
        assert(dst==expected);
    }
    std::puts("RGB565 OK: 65536 colors, 3000 slices");
}
