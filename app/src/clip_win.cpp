// CLIPS on Windows: Media Foundation's sink writer (its H.264 encoder) writing the MP4 to a path (clip.h). CLIP SOUND:
// a second stream, AAC (Windows' own encoder) from the sound's samples, written alongside the pictures (each picture:
// the sound up to half a second past it), the rest at the end
#ifdef _WIN32
#include "clip.h"
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include "pc/media_parts.h"
#include <algorithm>
#include <cstring>

namespace clip {

struct Encoder::Impl {
    IMFSinkWriter* writer = nullptr;
    DWORD stream = 0;
    int w = 0, h = 0, fps = kFps;
    bool mf = false, writing = false;
    bool withSound = false;     // (CLIP SOUND: its stream, the samples, how far they are written)
    DWORD soundStream = 0;
    std::vector<int16_t> pcm;
    size_t soundAt = 0;         // (frames written)
};

Encoder::Encoder() : impl_(new Impl) {}
Encoder::~Encoder() { close(); }

// the sound's stream (AAC, 48 kHz stereo, 192 kb/s) from 16-bit samples; false: none (the file made again without it)
static bool addSound(Encoder::Impl& m) {
    IMFMediaType* out = nullptr;
    MFCreateMediaType(&out);
    out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    out->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
    out->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    out->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
    out->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
    out->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
    HRESULT hr = m.writer->AddStream(out, &m.soundStream);
    out->Release();
    if (FAILED(hr)) return false;
    IMFMediaType* in = nullptr;
    MFCreateMediaType(&in);
    in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    in->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    in->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    in->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
    in->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
    in->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
    in->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 48000 * 4);
    hr = m.writer->SetInputMediaType(m.soundStream, in, nullptr);
    in->Release();
    return SUCCEEDED(hr);
}

// the sound's samples up to `untilUs` (all: -1), a tenth of a second a sample
static bool writeSound(Encoder::Impl& m, int64_t untilUs) {
    if (!m.withSound || !m.writing) return true;
    const size_t total = m.pcm.size() / 2;
    const size_t until = untilUs < 0 ? total : (std::min)(total, (size_t)(untilUs * 48000 / 1000000));
    while (m.soundAt < until) {
        const size_t n = (std::min<size_t>)(4800, total - m.soundAt);
        IMFMediaBuffer* buf = nullptr;
        if (FAILED(MFCreateMemoryBuffer((DWORD)(n * 4), &buf))) return false;
        BYTE* p = nullptr;
        buf->Lock(&p, nullptr, nullptr);
        std::memcpy(p, m.pcm.data() + m.soundAt * 2, n * 4);
        buf->Unlock();
        buf->SetCurrentLength((DWORD)(n * 4));
        IMFSample* s = nullptr;
        MFCreateSample(&s);
        s->AddBuffer(buf);
        s->SetSampleTime((LONGLONG)m.soundAt * 10000000LL / 48000);
        s->SetSampleDuration((LONGLONG)n * 10000000LL / 48000);
        const HRESULT hr = m.writer->WriteSample(m.soundStream, s);
        s->Release();
        buf->Release();
        if (FAILED(hr)) return false;
        m.soundAt += n;
    }
    return true;
}

bool Encoder::open(const std::string& path, int w, int h, int fps, int bitrate, bool withSound) {
    // (each clip afresh: the encoder is used again for the next clip, and one clip's failure had failed every clip
    // after it; the no-AAC retry below keeps its sound's note)
    if (impl_->writer || impl_->mf) close();
    err_.clear();
    if (withSound) soundErr_.clear();
    Impl& m = *impl_;
    m.w = w; m.h = h; m.fps = fps;
    m.withSound = false;
    m.pcm.clear();
    m.soundAt = 0;
    if (!mediaParts()) { err_ = "Windows' Media Feature Pack is missing"; return false; }
    if (FAILED(MFStartup(MF_VERSION))) { err_ = "Media Foundation would not start"; return false; }
    m.mf = true;
    const int wn = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    std::wstring wp(wn > 0 ? wn : 1, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &wp[0], wn);
    IMFAttributes* attr = nullptr;
    MFCreateAttributes(&attr, 1);
    if (attr) attr->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    HRESULT hr = MFCreateSinkWriterFromURL(wp.c_str(), nullptr, attr, &m.writer);
    if (attr) attr->Release();
    if (FAILED(hr)) { err_ = "could not make the file"; return false; }
    IMFMediaType* out = nullptr;
    MFCreateMediaType(&out);
    out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
    out->SetUINT32(MF_MT_AVG_BITRATE, (UINT32)bitrate);
    out->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    MFSetAttributeSize(out, MF_MT_FRAME_SIZE, (UINT32)w, (UINT32)h);
    MFSetAttributeRatio(out, MF_MT_FRAME_RATE, (UINT32)fps, 1);
    MFSetAttributeRatio(out, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    hr = m.writer->AddStream(out, &m.stream);
    out->Release();
    if (FAILED(hr)) { err_ = "no H.264 encoder"; return false; }
    IMFMediaType* in = nullptr;
    MFCreateMediaType(&in);
    in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    in->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    in->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    in->SetUINT32(MF_MT_DEFAULT_STRIDE, (UINT32)(w * 4));   // (rows top first, as frame() lays them)
    MFSetAttributeSize(in, MF_MT_FRAME_SIZE, (UINT32)w, (UINT32)h);
    MFSetAttributeRatio(in, MF_MT_FRAME_RATE, (UINT32)fps, 1);
    MFSetAttributeRatio(in, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    hr = m.writer->SetInputMediaType(m.stream, in, nullptr);
    in->Release();
    if (FAILED(hr)) { err_ = "the encoder takes no RGB"; return false; }
    if (withSound && !addSound(m)) {   // (no AAC here: the file begun again, without a sound)
        soundErr_ = "no AAC encoder";
        m.writer->Release();
        m.writer = nullptr;
        if (m.mf) { MFShutdown(); m.mf = false; }
        return open(path, w, h, fps, bitrate, false);
    }
    m.withSound = withSound;
    if (FAILED(m.writer->BeginWriting())) { err_ = "could not begin writing"; return false; }
    m.writing = true;
    return true;
}

std::string Encoder::info() const { return impl_->withSound ? "Media Foundation H.264, AAC" : "Media Foundation H.264"; }

bool Encoder::sound(std::vector<int16_t> pcm) {
    Impl& m = *impl_;
    if (!m.withSound || m.soundAt || !m.pcm.empty() || pcm.empty()) { if (soundErr_.empty()) soundErr_ = "no sound wanted, or too late"; return false; }
    m.pcm = std::move(pcm);
    return true;
}

bool Encoder::frame(const uint8_t* rgba, int64_t ptsUs) {
    Impl& m = *impl_;
    if (!m.writing) return false;
    const DWORD bytes = (DWORD)(m.w * m.h * 4);
    IMFMediaBuffer* buf = nullptr;
    if (FAILED(MFCreateMemoryBuffer(bytes, &buf))) { err_ = "out of memory"; return false; }
    BYTE* p = nullptr;
    buf->Lock(&p, nullptr, nullptr);
    for (int y = 0; y < m.h; ++y) {   // (RGBA, the bottom row first, into BGRA, the top row first)
        const uint8_t* src = rgba + (size_t)(m.h - 1 - y) * m.w * 4;
        BYTE* dst = p + (size_t)y * m.w * 4;
        for (int x = 0; x < m.w; ++x) {
            dst[x * 4] = src[x * 4 + 2];
            dst[x * 4 + 1] = src[x * 4 + 1];
            dst[x * 4 + 2] = src[x * 4];
            dst[x * 4 + 3] = 255;
        }
    }
    buf->Unlock();
    buf->SetCurrentLength(bytes);
    IMFSample* s = nullptr;
    MFCreateSample(&s);
    s->AddBuffer(buf);
    s->SetSampleTime((LONGLONG)ptsUs * 10);
    s->SetSampleDuration(10000000LL / m.fps);
    if (!writeSound(m, ptsUs + 500000)) { s->Release(); buf->Release(); err_ = "the sound was not taken"; return false; }
    const HRESULT hr = m.writer->WriteSample(m.stream, s);
    s->Release();
    buf->Release();
    if (FAILED(hr)) { err_ = "the encoder took no frame"; return false; }
    return true;
}

bool Encoder::close() {
    Impl& m = *impl_;
    bool ok = err_.empty();
    if (m.writer) {
        if (m.writing && ok && !writeSound(m, -1)) { err_ = "the sound was not taken"; ok = false; }
        if (m.writing) ok = SUCCEEDED(m.writer->Finalize()) && ok;
        m.writer->Release();
        m.writer = nullptr;
    }
    m.writing = false;
    m.pcm.clear();
    m.soundAt = 0;
    if (m.mf) { MFShutdown(); m.mf = false; }
    return ok;
}

}  // namespace clip
#endif
