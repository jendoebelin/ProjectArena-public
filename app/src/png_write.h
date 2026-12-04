// A PNG of an RGB picture (SCORE CARD, 0.3.28), with no library: each row filtered by its left neighbour ("Sub"), so a
// flat colour is all zeros, and deflated with the fixed codes and runs of one byte repeated (a run of zeros, a card's
// background: a few bits). Enough for pictures of flat colours and text; not a general compressor.
#pragma once
#include <cstdint>
#include <vector>

namespace png {

namespace detail {
inline uint32_t crc(const uint8_t* p, size_t n, uint32_t c = 0xFFFFFFFFu) {
    static uint32_t table[256];
    static bool made = false;
    if (!made) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t v = i;
            for (int k = 0; k < 8; ++k) v = (v & 1) ? 0xEDB88320u ^ (v >> 1) : v >> 1;
            table[i] = v;
        }
        made = true;
    }
    for (size_t i = 0; i < n; ++i) c = table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c;
}
struct Bits {
    std::vector<uint8_t>& out;
    uint32_t acc = 0;
    int n = 0;
    explicit Bits(std::vector<uint8_t>& o) : out(o) {}
    void put(uint32_t v, int count) {   // (the low `count` bits of v, the first first: deflate's order)
        for (int i = 0; i < count; ++i) {
            acc |= ((v >> i) & 1u) << n;
            if (++n == 8) { out.push_back((uint8_t)acc); acc = 0; n = 0; }
        }
    }
    void code(uint32_t c, int len) { for (int i = len - 1; i >= 0; --i) put((c >> i) & 1u, 1); }   // (a Huffman code: its top bit first)
    void flush() { if (n) { out.push_back((uint8_t)acc); acc = 0; n = 0; } }
};
inline void symbol(Bits& b, int s) {   // the fixed literal / length codes
    if (s <= 143) b.code(0x30u + (uint32_t)s, 8);
    else if (s <= 255) b.code(0x190u + (uint32_t)(s - 144), 9);
    else if (s <= 279) b.code((uint32_t)(s - 256), 7);
    else b.code(0xC0u + (uint32_t)(s - 280), 8);
}
inline void length(Bits& b, int len) {   // a match's length (3-258), then its distance: 1 (the byte before)
    static const int base[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const int extra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    int i = 28;
    while (i > 0 && base[i] > len) --i;
    symbol(b, 257 + i);
    if (extra[i]) b.put((uint32_t)(len - base[i]), extra[i]);
    b.code(0, 5);   // (distance code 0: 1)
}
inline void be32(std::vector<uint8_t>& o, uint32_t v) { o.push_back(v >> 24); o.push_back(v >> 16); o.push_back(v >> 8); o.push_back((uint8_t)v); }
inline void chunk(std::vector<uint8_t>& o, const char* type, const std::vector<uint8_t>& data) {
    be32(o, (uint32_t)data.size());
    const size_t at = o.size();
    o.insert(o.end(), type, type + 4);
    o.insert(o.end(), data.begin(), data.end());
    be32(o, crc(o.data() + at, data.size() + 4) ^ 0xFFFFFFFFu);
}
}  // namespace detail

// rgb: w x h pixels, 3 bytes each, the top row first
inline std::vector<uint8_t> encode(const uint8_t* rgb, int w, int h) {
    using namespace detail;
    std::vector<uint8_t> raw;   // the filtered rows: each its filter (1, Sub) then its bytes
    raw.reserve((size_t)h * (w * 3 + 1));
    for (int y = 0; y < h; ++y) {
        const uint8_t* r = rgb + (size_t)y * w * 3;
        raw.push_back(1);
        for (int x = 0; x < w * 3; ++x) raw.push_back((uint8_t)(r[x] - (x >= 3 ? r[x - 3] : 0)));
    }
    std::vector<uint8_t> z = {0x78, 0x01};   // (zlib: deflate, no dictionary)
    Bits b(z);
    b.put(1, 1);   // (the last block)
    b.put(1, 2);   // (fixed codes)
    for (size_t i = 0; i < raw.size();) {
        size_t run = 0;   // (the same byte again, from the next one on)
        if (i > 0)
            while (i + run < raw.size() && run < 258 && raw[i + run] == raw[i - 1]) ++run;
        if (run >= 3) { length(b, (int)run); i += run; }
        else { symbol(b, raw[i]); ++i; }
    }
    symbol(b, 256);   // (the block's end)
    b.flush();
    uint32_t s1 = 1, s2 = 0;   // (Adler-32 of the raw rows)
    for (uint8_t v : raw) { s1 = (s1 + v) % 65521u; s2 = (s2 + s1) % 65521u; }
    be32(z, (s2 << 16) | s1);
    std::vector<uint8_t> out = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::vector<uint8_t> ihdr;
    be32(ihdr, (uint32_t)w);
    be32(ihdr, (uint32_t)h);
    ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});   // (8 bits, RGB, deflate, filters, not interlaced)
    chunk(out, "IHDR", ihdr);
    chunk(out, "IDAT", z);
    chunk(out, "IEND", {});
    return out;
}

}  // namespace png
