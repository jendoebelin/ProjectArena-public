// Optional libopus path for the supplied single-stream stereo Ogg Opus file.
// The loader checks page CRCs, builds the packet index and creates a decoder.
// The mixer's history and scratch space fit in the decoder plus one 20 ms block.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>
#include <opus.h>

namespace arena_music {
class OpusPlayer {
    static constexpr unsigned Frames = 960;
    struct Packet { uint32_t offset, size; };
    std::vector<Packet> packets_;
    const uint8_t* file_ = nullptr;
    unsigned skip_ = 0, trim_ = 0;
    OpusDecoder* decoder_ = nullptr;
    float block_[2 * Frames]{};
    size_t next_ = 0;
    unsigned read_ = 0, end_ = 0;

    static uint32_t le32(const uint8_t* p) {
        return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    }
    static bool validPage(const uint8_t* p, size_t bytes) {
        uint32_t crc = 0;
        for (size_t i = 0; i < bytes; ++i) {
            if (i < 22 || i >= 26) crc ^= uint32_t(p[i]) << 24;
            for (int j = 0; j < 8; ++j)
                crc = (crc << 1) ^ ((crc >> 31) ? 0x04c11db7u : 0u);
        }
        return crc == le32(p + 22);
    }
    bool index(const uint8_t* data, size_t size) {
        if (!data || size < 27 || size > 16u * 1024 * 1024) return false;
        uint32_t serial = le32(data + 14), sequence = 0, headers = 0;
        packets_.clear();
        for (size_t pos = 0; pos < size;) {
            const uint8_t* page = data + pos;
            // Stock bundler outputs complete packets, with no chains or continuations.
            if (size - pos < 27 || std::memcmp(page, "OggS", 4) || page[4] ||
                (sequence == 0 ? page[5] != 2 : (page[5] & ~4)) ||
                le32(page + 14) != serial || le32(page + 18) != sequence++) return false;
            const unsigned count = page[26];
            if (!count || 27u + count > size - pos || page[26 + count] == 255) return false;
            size_t begin = pos + 27 + count, end = begin;
            for (unsigned i = 0; i < count; ++i) {
                end += page[27 + i];
                if (end > size) return false;
                if (page[27 + i] == 255) continue;
                const size_t bytes = end - begin;
                const uint8_t* packet = data + begin;
                if (!headers) {
                    // Version 1, two channels, zero output gain, family 0.
                    if (bytes != 19 || std::memcmp(packet, "OpusHead", 8) || packet[8] != 1 ||
                        packet[9] != 2 || packet[16] || packet[17] || packet[18]) return false;
                    skip_ = unsigned(packet[10]) + 256u * packet[11];
                    if (skip_ >= Frames) return false;
                    ++headers;
                } else if (headers == 1) {
                    if (bytes < 8 || std::memcmp(packet, "OpusTags", 8)) return false;
                    ++headers;
                } else {
                    if (!bytes || packets_.size() >= 60000 ||
                        opus_packet_get_nb_samples(packet, int(bytes), 48000) != int(Frames)) return false;
                    packets_.push_back({uint32_t(begin), uint32_t(bytes)});
                }
                begin = end;
            }
            if (!validPage(page, end - pos)) return false;
            pos = end;
            if (page[5] & 4u) {
                const uint32_t decoded = uint32_t(packets_.size() * Frames);
                const uint32_t granule = le32(page + 6);
                if (pos != size || le32(page + 10) || granule <= skip_ || granule > decoded) return false;
                trim_ = decoded - granule;
                return trim_ < Frames;
            }
        }
        return false;
    }
    bool decode() {
        if (next_ == packets_.size()) {
            if (opus_decoder_ctl(decoder_, OPUS_RESET_STATE) != OPUS_OK) return false;
            next_ = 0;
        }
        read_ = next_ ? 0 : skip_;
        const Packet packet = packets_[next_++];
        end_ = Frames - (next_ == packets_.size() ? trim_ : 0);
        return opus_decode_float(decoder_, file_ + packet.offset, int(packet.size), block_, Frames, 0) == int(Frames);
    }
public:
    OpusPlayer() = default;
    OpusPlayer(const OpusPlayer&) = delete;
    OpusPlayer& operator=(const OpusPlayer&) = delete;
    ~OpusPlayer() { if (decoder_) opus_decoder_destroy(decoder_); }
    bool ready() const { return decoder_ != nullptr; }
    bool start(const uint8_t* data, size_t size) {
        if (ready() || !index(data, size)) return false;
        int error = OPUS_OK;
        decoder_ = opus_decoder_create(48000, 2, &error);
        if (!decoder_) return false;
        file_ = data;
        if (error == OPUS_OK && decode()) return true;
        opus_decoder_destroy(decoder_);
        decoder_ = nullptr;
        return false;
    }
    bool frame(float& l, float& r) {
        if (!ready() || (read_ == end_ && !decode())) return false;
        l = block_[read_ * 2];
        r = block_[read_ * 2 + 1];
        ++read_;
        return true;
    }
};
} // namespace arena_music
