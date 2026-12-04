// A developer's tool: a frame of an MP4 as a picture (Windows' own decoder, Media Foundation), to look at the game's
// clips (CLIPS, app/src/clip.h) on the PC. Usage: mp4_frames.exe CLIP.mp4 OUT.ppm [FRAME]   (prints the frames and size)
// or mp4_frames.exe CLIP.mp4 OUT.wav: its sound track (CLIP SOUND) as a WAV
// Build: tools/build_mp4_frames.bat
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// CLIP SOUND (0.3.28): OUT.wav instead: the clip's sound track decoded (16-bit PCM, as Windows' AAC decoder gives it),
// written as a WAV, its rate, channels, length and loudest sample printed; no sound track: says so, exit 1
static int soundOut(IMFSourceReader* rd, const char* clipPath, const char* out) {
    IMFMediaType* t = nullptr;
    MFCreateMediaType(&t);
    t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    t->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    t->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    if (FAILED(rd->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, t))) {
        std::printf("mp4_frames: %s has no sound track\n", clipPath);
        return 1;
    }
    IMFMediaType* cur = nullptr;
    rd->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, &cur);
    UINT32 rate = 0, ch = 0;
    cur->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
    cur->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
    std::vector<int16_t> pcm;
    for (;;) {
        DWORD flags = 0;
        IMFSample* s = nullptr;
        if (FAILED(rd->ReadSample((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags, nullptr, &s))) break;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
        if (!s) continue;
        IMFMediaBuffer* b = nullptr;
        s->ConvertToContiguousBuffer(&b);
        BYTE* p = nullptr;
        DWORD len = 0;
        b->Lock(&p, nullptr, &len);
        pcm.insert(pcm.end(), (const int16_t*)p, (const int16_t*)p + len / 2);
        b->Unlock();
        b->Release();
        s->Release();
    }
    int peak = 0;
    for (const int16_t v : pcm) peak = (std::max)(peak, std::abs((int)v));
    const double secs = rate && ch ? (double)pcm.size() / ch / rate : 0;
    std::printf("mp4_frames: %s: sound %u Hz, %u channels, %.2f s, loudest %.1f dB\n", clipPath, rate, ch, secs,
                peak ? 20.0 * std::log10(peak / 32768.0) : -99.0);
    if (FILE* f = std::fopen(out, "wb")) {
        const uint32_t data = (uint32_t)(pcm.size() * 2), riff = 36 + data, fmtLen = 16, byteRate = rate * ch * 2;
        const uint16_t tag = 1, chans = (uint16_t)ch, align = (uint16_t)(ch * 2), bits = 16;
        std::fwrite("RIFF", 1, 4, f); std::fwrite(&riff, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f); std::fwrite(&fmtLen, 4, 1, f);
        std::fwrite(&tag, 2, 1, f); std::fwrite(&chans, 2, 1, f); std::fwrite(&rate, 4, 1, f); std::fwrite(&byteRate, 4, 1, f);
        std::fwrite(&align, 2, 1, f); std::fwrite(&bits, 2, 1, f); std::fwrite("data", 1, 4, f); std::fwrite(&data, 4, 1, f);
        std::fwrite(pcm.data(), 2, pcm.size(), f);
        std::fclose(f);
    }
    return pcm.empty() ? 1 : 0;
}

int main(int argc, char** argv) {
    if (argc < 3) { std::printf("usage: mp4_frames CLIP.mp4 OUT.ppm [FRAME]   or   mp4_frames CLIP.mp4 OUT.wav (its sound)\n"); return 2; }
    const int want = argc > 3 ? std::atoi(argv[3]) : 0;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    MFStartup(MF_VERSION);
    {
        const size_t ol = std::strlen(argv[2]);
        if (ol > 4 && !_stricmp(argv[2] + ol - 4, ".wav")) {
            IMFSourceReader* ar = nullptr;
            std::wstring ap(argv[1], argv[1] + std::strlen(argv[1]));
            if (FAILED(MFCreateSourceReaderFromURL(ap.c_str(), nullptr, &ar))) { std::printf("mp4_frames: can't open %s\n", argv[1]); return 1; }
            const int r = soundOut(ar, argv[1], argv[2]);
            ar->Release();
            MFShutdown();
            return r;
        }
    }
    IMFAttributes* attr = nullptr;
    MFCreateAttributes(&attr, 1);
    attr->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);   // (decoded and turned into RGB32 for us)
    IMFSourceReader* rd = nullptr;
    std::wstring path(argv[1], argv[1] + std::strlen(argv[1]));
    if (FAILED(MFCreateSourceReaderFromURL(path.c_str(), attr, &rd))) { std::printf("mp4_frames: can't open %s\n", argv[1]); return 1; }
    IMFMediaType* t = nullptr;
    MFCreateMediaType(&t);
    t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    t->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    if (FAILED(rd->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, t))) { std::printf("mp4_frames: no RGB32\n"); return 1; }
    IMFMediaType* cur = nullptr;
    rd->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur);
    UINT32 w = 0, h = 0;
    MFGetAttributeSize(cur, MF_MT_FRAME_SIZE, &w, &h);
    int n = 0;
    bool saved = false;
    for (;;) {
        DWORD flags = 0;
        LONGLONG ts = 0;
        IMFSample* s = nullptr;
        if (FAILED(rd->ReadSample((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, &ts, &s))) break;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
        if (!s) continue;
        if (n == want && !saved) {
            IMFMediaBuffer* b = nullptr;
            s->GetBufferByIndex(0, &b);
            IMF2DBuffer* b2 = nullptr;
            BYTE* p = nullptr;
            LONG pitch = (LONG)w * 4;
            DWORD len = 0;
            // (the decoder's rows may be padded: its own pitch, from the 2D buffer when it has one)
            if (SUCCEEDED(b->QueryInterface(IID_PPV_ARGS(&b2)))) b2->Lock2D(&p, &pitch);
            else {
                b->Lock(&p, nullptr, &len);
                UINT32 st = 0;   // (else the type's own stride, or the length shared out among the rows)
                // (the length first: a 1080-wide picture came in rows of 1088 while its type said 1080, 2026-12-01)
                if (h && len % h == 0 && len / h >= w * 4) pitch = (LONG)(len / h);
                else if (SUCCEEDED(cur->GetUINT32(MF_MT_DEFAULT_STRIDE, &st)) && (LONG)st >= (LONG)w * 4) pitch = (LONG)st;
            }
            std::printf("mp4_frames: rows %ld bytes apart (%u wide), buffer %lu bytes (%.1f a row), %s\n", (long)pitch, w,
                        (unsigned long)len, h ? (double)len / h : 0.0, b2 ? "2D" : "plain");
            if (FILE* f = std::fopen(argv[2], "wb")) {
                std::fprintf(f, "P6\n%u %u\n255\n", w, h);
                for (UINT32 y = 0; y < h; ++y)
                    for (UINT32 x = 0; x < w; ++x) { const BYTE* q = p + (LONG)y * pitch + (size_t)x * 4; const BYTE rgb[3] = {q[2], q[1], q[0]}; std::fwrite(rgb, 1, 3, f); }
                std::fclose(f);
                saved = true;
            }
            if (b2) { b2->Unlock2D(); b2->Release(); } else b->Unlock();
            b->Release();
        }
        s->Release();
        ++n;
    }
    std::printf("mp4_frames: %s: %ux%u, %d frames%s\n", argv[1], w, h, n, saved ? "" : " (that frame isn't there)");
    rd->Release();
    MFShutdown();
    return saved ? 0 : 1;
}
