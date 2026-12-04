// ASTC textures (0.3.28): the shipped copy of a .tex may be "STXA" (tools/compress_textures.py makes them; the
// repository and the PC keep raw "STEX"). Read here, with nothing of the graphics chip, so render.cpp and the tests
// (app/tests/test_packed.cpp, against the tool's own files) read them the same way.
// "STXA", u32 width, height, block x, block y, levels, flags (1: sRGB colour); then each level, largest first: u32
// bytes, its ASTC blocks (16 bytes each); each level half the one before (at least 1).
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace stxa {
constexpr size_t kHeader = 28;
struct Level { uint32_t w, h; size_t at, bytes; };
// the bytes of one level's blocks
inline size_t levelBytes(uint32_t w, uint32_t h, uint32_t bx, uint32_t by) {
    return size_t((w + bx - 1) / bx) * ((h + by - 1) / by) * 16;
}
// d: an STXA file; h6: its header (width, height, block x, block y, levels, flags); out: its levels in order, up to the
// first one that is broken (fewer than h6[4]: the file is cut or wrong). false: not an STXA file
inline bool parse(const uint8_t* d, size_t n, uint32_t h6[6], std::vector<Level>& out) {
    out.clear();
    if (n < kHeader || std::memcmp(d, "STXA", 4) != 0) return false;
    std::memcpy(h6, d + 4, 6 * sizeof(uint32_t));
    if (h6[2] == 0 || h6[3] == 0) return true;   // (no levels: a block size of 0)
    size_t p = kHeader;
    uint32_t lw = h6[0], lh = h6[1];
    for (uint32_t lv = 0; lv < h6[4] && p + 4 <= n; ++lv) {
        uint32_t m;
        std::memcpy(&m, d + p, 4);
        p += 4;
        if (m != levelBytes(lw, lh, h6[2], h6[3]) || p + m > n) break;
        out.push_back({lw, lh, p, m});
        p += m;
        lw = lw > 1 ? lw / 2 : 1;
        lh = lh > 1 ? lh / 2 : 1;
    }
    return true;
}
}  // namespace stxa
