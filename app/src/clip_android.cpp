// CLIPS on Android: the headset's own H.264 encoder (MediaCodec, its input buffers in NV12) and MediaMuxer writing the
// MP4 to a file descriptor (clip.h). CLIP SOUND: the headset's AAC encoder makes the whole sound first (Encoder::sound,
// before the first frame); the muxer, started once the video's format is known, takes both tracks, the sound written
// alongside the pictures (each picture: the sound up to half a second past it), the rest at the end
#ifdef __ANDROID__
#include "clip.h"
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>
#include <media/NdkMediaMuxer.h>
#include <algorithm>
#include <chrono>
#include <cstring>

namespace clip {

struct Encoder::Impl {
    AMediaCodec* codec = nullptr;
    AMediaMuxer* mux = nullptr;
    int track = -1;
    bool muxing = false, eos = false;
    int w = 0, h = 0, stride = 0, slice = 0;
    int64_t lastPts = -1;
    std::vector<uint8_t> nv12;
    std::string inFormat;
    // CLIP SOUND: its AAC, made before the pictures (its format and each packet), and the next packet to write
    bool withSound = false;
    AMediaFormat* soundFormat = nullptr;
    int soundTrack = -1;
    struct Packet { std::vector<uint8_t> data; int64_t pts; };
    std::vector<Packet> packets;
    size_t nextPacket = 0;
};

Encoder::Encoder() : impl_(new Impl) {}
Encoder::~Encoder() { close(); }

namespace {
// RGBA (the bottom row first) to NV12 (the top row first): BT.709, limited range
void toNv12(const uint8_t* rgba, int w, int h, int stride, int slice, uint8_t* out) {
    uint8_t* Y = out;
    uint8_t* UV = out + (size_t)stride * slice;
    for (int y = 0; y < h; ++y) {
        const uint8_t* row = rgba + (size_t)(h - 1 - y) * w * 4;
        uint8_t* yr = Y + (size_t)y * stride;
        for (int x = 0; x < w; ++x) {
            const int r = row[x * 4], g = row[x * 4 + 1], b = row[x * 4 + 2];
            yr[x] = (uint8_t)std::min(235, std::max(16, ((47 * r + 157 * g + 16 * b + 128) >> 8) + 16));
        }
        if (y & 1) continue;
        uint8_t* uvr = UV + (size_t)(y / 2) * stride;
        const uint8_t* row2 = rgba + (size_t)(h - 1 - std::min(h - 1, y + 1)) * w * 4;
        for (int x = 0; x + 1 < w; x += 2) {
            int r = 0, g = 0, b = 0;
            for (const uint8_t* q : {row + x * 4, row + x * 4 + 4, row2 + x * 4, row2 + x * 4 + 4}) { r += q[0]; g += q[1]; b += q[2]; }
            r /= 4; g /= 4; b /= 4;
            uvr[x] = (uint8_t)std::min(240, std::max(16, ((-26 * r - 87 * g + 112 * b + 128) >> 8) + 128));
            uvr[x + 1] = (uint8_t)std::min(240, std::max(16, ((112 * r - 102 * g - 10 * b + 128) >> 8) + 128));
        }
    }
}
}  // namespace

bool Encoder::open(int fd, int w, int h, int fps, int bitrate, bool withSound) {
    // (each clip afresh: the encoder is the clip job's, used again for the next clip; a second clip had kept the first's
    // "muxing" and was made without its sound, and one clip's failure had failed every clip after it: review, 12-03)
    close();
    *impl_ = Impl{};
    err_.clear();
    soundErr_.clear();
    Impl& m = *impl_;
    m.w = w; m.h = h;
    m.withSound = withSound;
    m.codec = AMediaCodec_createEncoderByType("video/avc");
    if (!m.codec) { err_ = "no H.264 encoder"; return false; }
    AMediaFormat* f = AMediaFormat_new();
    AMediaFormat_setString(f, AMEDIAFORMAT_KEY_MIME, "video/avc");
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_WIDTH, w);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_HEIGHT, h);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_BIT_RATE, bitrate);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_FRAME_RATE, fps);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_I_FRAME_INTERVAL, 1);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_COLOR_FORMAT, 21);   // (COLOR_FormatYUV420SemiPlanar: NV12)
    const media_status_t st = AMediaCodec_configure(m.codec, f, nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE);
    AMediaFormat_delete(f);
    if (st != AMEDIA_OK || AMediaCodec_start(m.codec) != AMEDIA_OK) { err_ = "the encoder would not start"; return false; }
    m.stride = w; m.slice = h;
    if (AMediaFormat* in = AMediaCodec_getInputFormat(m.codec)) {   // (its own rows: some want them padded)
        if (const char* str = AMediaFormat_toString(in)) m.inFormat = str;
        int32_t v = 0;
        if (AMediaFormat_getInt32(in, "stride", &v) && v >= w) m.stride = v;
        if (AMediaFormat_getInt32(in, "slice-height", &v) && v >= h) m.slice = v;
        AMediaFormat_delete(in);
    }
    m.nv12.assign((size_t)m.stride * m.slice * 3 / 2, 0);
    m.mux = AMediaMuxer_new(fd, AMEDIAMUXER_OUTPUT_FORMAT_MPEG_4);
    if (!m.mux) { err_ = "no muxer"; return false; }
    return true;
}

namespace {
// the sound's packets up to `untilUs` (all: -1) into the muxer; false: the muxer refused one
bool writeSound(Encoder::Impl& m, int64_t untilUs) {
    if (!m.muxing || m.soundTrack < 0) return true;
    for (; m.nextPacket < m.packets.size() && (untilUs < 0 || m.packets[m.nextPacket].pts <= untilUs); ++m.nextPacket) {
        const Encoder::Impl::Packet& k = m.packets[m.nextPacket];
        AMediaCodecBufferInfo info{};
        info.offset = 0;
        info.size = (int32_t)k.data.size();
        info.presentationTimeUs = k.pts;
        info.flags = 0;
        if (AMediaMuxer_writeSampleData(m.mux, (size_t)m.soundTrack, k.data.data(), &info) != AMEDIA_OK) return false;
    }
    return true;
}

bool drain(Encoder::Impl& m, bool untilEnd, std::string& err) {
    for (int spins = 0; spins < (untilEnd ? 400 : 8); ++spins) {
        AMediaCodecBufferInfo info;
        const ssize_t i = AMediaCodec_dequeueOutputBuffer(m.codec, &info, untilEnd ? 10000 : 0);
        if (i == AMEDIACODEC_INFO_TRY_AGAIN_LATER) { if (!untilEnd) return true; continue; }
        if (i == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
            AMediaFormat* of = AMediaCodec_getOutputFormat(m.codec);
            m.track = (int)AMediaMuxer_addTrack(m.mux, of);
            AMediaFormat_delete(of);
            if (m.withSound && m.soundFormat && !m.packets.empty()) m.soundTrack = (int)AMediaMuxer_addTrack(m.mux, m.soundFormat);
            if (m.track < 0 || AMediaMuxer_start(m.mux) != AMEDIA_OK) { err = "the muxer would not start"; return false; }
            m.muxing = true;
            continue;
        }
        if (i == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) continue;
        if (i < 0) { err = "the encoder failed"; return false; }
        size_t size = 0;
        uint8_t* buf = AMediaCodec_getOutputBuffer(m.codec, (size_t)i, &size);
        if (buf && info.size > 0 && m.muxing && !(info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG)) {
            // (the sound alongside: up to half a second past this picture; the file failed if either is refused: a
            // full headset, say)
            if (AMediaMuxer_writeSampleData(m.mux, (size_t)m.track, buf + info.offset, &info) != AMEDIA_OK ||
                !writeSound(m, info.presentationTimeUs + 500000)) {
                AMediaCodec_releaseOutputBuffer(m.codec, (size_t)i, false);
                err = "the file was not written";
                return false;
            }
        }
        AMediaCodec_releaseOutputBuffer(m.codec, (size_t)i, false);
        if (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) { m.eos = true; return true; }
    }
    return !untilEnd;   // (to the end: it never came)
}
}  // namespace

// the whole sound through the headset's AAC encoder (48 kHz stereo, 192 kb/s), its packets kept for the muxer
static bool encodeSound(Encoder::Impl& m, const std::vector<int16_t>& pcm, std::string& err) {
    AMediaCodec* c = AMediaCodec_createEncoderByType("audio/mp4a-latm");
    if (!c) { err = "no AAC encoder"; return false; }
    AMediaFormat* f = AMediaFormat_new();
    AMediaFormat_setString(f, AMEDIAFORMAT_KEY_MIME, "audio/mp4a-latm");
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_SAMPLE_RATE, 48000);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_CHANNEL_COUNT, 2);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_BIT_RATE, 192000);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_AAC_PROFILE, 2);   // (AAC LC)
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_MAX_INPUT_SIZE, 16384);
    const media_status_t st = AMediaCodec_configure(c, f, nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE);
    AMediaFormat_delete(f);
    if (st != AMEDIA_OK || AMediaCodec_start(c) != AMEDIA_OK) { AMediaCodec_delete(c); err = "the AAC encoder would not start"; return false; }
    // (the encoder's own delay: its first 2048 samples out are its own, and the muxer doesn't mark them, so every player
    // played the sound that much late: 42.7 ms, Quest 3, 2026-12-02, tools/run_cliptest_win.py. So the sound is given
    // from 2048 samples in, and comes out in step with the pictures; the clip's first 43 ms of sound go)
    constexpr size_t kAacDelay = 2048;
    const size_t from = std::min(pcm.size(), kAacDelay * 2);
    size_t pos = from;   // (samples given: two a frame)
    bool inDone = false, outDone = false, broke = false;
    // (10 s at most, and an error from the encoder ends it: either way the clip is made without its sound; a broken
    // encoder had kept the clip's worker going round here for up to half an hour)
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    for (int spins = 0; !outDone && !broke && spins < 400000; ++spins) {
        if ((spins & 63) == 0 && std::chrono::steady_clock::now() > until) break;
        if (!inDone) {
            const ssize_t i = AMediaCodec_dequeueInputBuffer(c, 2000);
            if (i < 0 && i != AMEDIACODEC_INFO_TRY_AGAIN_LATER) { broke = true; break; }
            if (i >= 0) {
                size_t cap = 0;
                uint8_t* buf = AMediaCodec_getInputBuffer(c, (size_t)i, &cap);
                const size_t n = buf ? std::min(pcm.size() - pos, cap / 4 * 2) : 0;
                const uint64_t pts = (uint64_t)((pos - from) / 2) * 1000000ull / 48000ull;
                if (n == 0) {
                    AMediaCodec_queueInputBuffer(c, (size_t)i, 0, 0, pts, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
                    inDone = true;
                } else {
                    std::memcpy(buf, pcm.data() + pos, n * 2);
                    AMediaCodec_queueInputBuffer(c, (size_t)i, 0, n * 2, pts, 0);
                    pos += n;
                }
            }
        }
        AMediaCodecBufferInfo info;
        const ssize_t o = AMediaCodec_dequeueOutputBuffer(c, &info, inDone ? 5000 : 0);
        if (o == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
            if (m.soundFormat) AMediaFormat_delete(m.soundFormat);
            m.soundFormat = AMediaCodec_getOutputFormat(c);
            continue;
        }
        if (o == AMEDIACODEC_INFO_TRY_AGAIN_LATER || o == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) continue;   // (none yet)
        if (o < 0) { broke = true; break; }   // (an error)
        size_t size = 0;
        uint8_t* buf = AMediaCodec_getOutputBuffer(c, (size_t)o, &size);
        if (buf && info.size > 0 && !(info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG))
            m.packets.push_back({std::vector<uint8_t>(buf + info.offset, buf + info.offset + info.size), info.presentationTimeUs});
        AMediaCodec_releaseOutputBuffer(c, (size_t)o, false);
        if (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) outDone = true;
    }
    AMediaCodec_stop(c);
    AMediaCodec_delete(c);
    if (!outDone || !m.soundFormat || m.packets.empty()) {
        err = broke ? "the AAC encoder failed" : !outDone ? "the AAC encoder never finished" : "the AAC encoder made nothing";
        return false;
    }
    return true;
}

bool Encoder::sound(std::vector<int16_t> pcm) {
    Impl& m = *impl_;
    if (!m.withSound || m.muxing || pcm.empty()) { soundErr_ = "no sound wanted, or too late"; m.withSound = false; return false; }
    m.packets.clear();
    m.nextPacket = 0;
    if (!encodeSound(m, pcm, soundErr_)) {
        m.withSound = false;   // (the clip without it)
        m.packets.clear();
        return false;
    }
    return true;
}

std::string Encoder::info() const {
    const Impl& m = *impl_;
    return "stride " + std::to_string(m.stride) + ", slice " + std::to_string(m.slice) + "; " + m.inFormat;
}

bool Encoder::frame(const uint8_t* rgba, int64_t ptsUs) {
    Impl& m = *impl_;
    if (!m.codec || !m.mux) return false;
    toNv12(rgba, m.w, m.h, m.stride, m.slice, m.nv12.data());
    for (int tries = 0; tries < 200; ++tries) {
        const ssize_t i = AMediaCodec_dequeueInputBuffer(m.codec, 5000);
        if (i >= 0) {
            size_t cap = 0;
            uint8_t* buf = AMediaCodec_getInputBuffer(m.codec, (size_t)i, &cap);
            const size_t n = std::min(cap, m.nv12.size());
            if (buf) std::memcpy(buf, m.nv12.data(), n);
            AMediaCodec_queueInputBuffer(m.codec, (size_t)i, 0, n, (uint64_t)ptsUs, 0);
            m.lastPts = ptsUs;
            return drain(m, false, err_);
        }
        if (!drain(m, false, err_)) return false;   // (output waiting: taken, then the input again)
    }
    err_ = "the encoder took no frame";
    return false;
}

bool Encoder::close() {
    Impl& m = *impl_;
    bool ok = err_.empty();
    if (m.codec) {
        if (ok && m.mux) {
            for (int tries = 0; tries < 200; ++tries) {
                const ssize_t i = AMediaCodec_dequeueInputBuffer(m.codec, 5000);
                if (i >= 0) {
                    AMediaCodec_queueInputBuffer(m.codec, (size_t)i, 0, 0, (uint64_t)std::max<int64_t>(0, m.lastPts + 1),
                                                 AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
                    break;
                }
                drain(m, false, err_);
            }
            ok = drain(m, true, err_) && m.eos;
            if (ok && !writeSound(m, -1)) { err_ = "the file was not written"; ok = false; }   // (the rest of the sound)
        }
        AMediaCodec_stop(m.codec);
        AMediaCodec_delete(m.codec);
        m.codec = nullptr;
    }
    if (m.mux) {
        if (m.muxing && AMediaMuxer_stop(m.mux) != AMEDIA_OK) {   // (the file's end not written: unplayable)
            if (err_.empty()) err_ = "the file was not finished";
            ok = false;
        }
        AMediaMuxer_delete(m.mux);
        m.mux = nullptr;
        ok = ok && m.muxing;
    }
    if (m.soundFormat) { AMediaFormat_delete(m.soundFormat); m.soundFormat = nullptr; }
    m.packets.clear();
    return ok;
}

}  // namespace clip
#endif
