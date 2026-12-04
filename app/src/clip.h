// CLIPS (0.3.28, REPLAYS' step 3; the owner, 2026-12-01: "how do I export or save to headset, go ahead with those
// functions"): a stretch of a replay made into a video (MP4, H.264, 30 frames a second), drawn frame by frame by the game
// and handed here a picture at a time. On Android the headset's own encoder (MediaCodec, MediaMuxer) writes it to a file
// descriptor (the gallery's: MediaStore, main.cpp); on Windows Media Foundation writes it to a path.
// AS YOU WATCHED IT (the owner's choice, 2026-12-01): the clip is what was on the replay screen, the cameras you switched
// to and the speed: while a replay plays, each picture's moment (its replay time and the camera's place) goes into a
// history; SAVE A CLIP takes its last 30 seconds (paused stretches left out) and the clip's frames are those moments,
// 30 a second, each between the two pictures it falls between (clip::Timeline, kept free of the app for the tests).
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "flight_sound.h"
#include "math3d.h"

namespace clip {

constexpr float kMaxSeconds = 30.f;   // a clip's length at most
constexpr int kFps = 30;

// one picture of a replay as it was watched: when (the watcher's seconds), the replay's time, where the camera was
struct Seen { double wall = 0; float replayT = 0; Pose eye; };

// the watched moments a clip is made of: the last `seconds` of watching (a moment the replay didn't move on from, paused,
// left out), then each frame of the clip, 1/kFps apart in watched time
class Timeline {
public:
    void add(const Seen& s);                 // (each picture drawn while a replay plays; a restart or seek: a new stretch)
    void clear() { seen_.clear(); }
    bool empty() const { return seen_.size() < 2; }
    // the frames of a clip of the last `seconds` watched: each its replay time and camera; false if too little was watched
    bool frames(float seconds, std::vector<Seen>& out) const;
    float watched() const;                   // seconds of watching kept (paused stretches out)
private:
    std::vector<Seen> seen_;   // (oldest first; trimmed to a little over kMaxSeconds of watching)
};

// CLIP SOUND (0.3.28; the owner, 2026-12-02: "go ahead with the game's sounds in clips"): a clip's own sound, the game's
// sounds made again from its match. Each event's sound (a throw, a hit, a block, a bounce, a round's end ...) when the
// replay, playing on, passed it, heard from the clip's camera as a spectator hears the game; the balls in flight (BALL IN
// FLIGHT's whoosh, each as it flew at the camera); the last ten seconds' ticks; the arena's hum under it all. Never voice
// (the game never records it), never the music. Planned by the game, which knows its sounds (main.cpp clipSoundPlan),
// then mixed here on the clip's own thread: 48 kHz stereo, through WARMER's shelf as the game's sounds are, made as loud
// as a video's (gain: kSoundGain from the game), the whole of it turned down if its loudest moment would pass kSoundPeak
struct SoundData { std::vector<float> samples; int channels = 1; };   // a sound, 48 kHz (mono or stereo, interleaved)
struct SoundHit { int sound = -1; double at = 0; float gain = 1, pan = 0; bool loop = false; };   // when: clip seconds
struct SoundPlan {
    static constexpr int kFlights = 4;   // (balls heard flying at once: each player's)
    double seconds = 0;                  // (the clip's length)
    float gain = 1.f;                    // (over the game's own mix: the game's clips, kSoundGain)
    std::vector<std::string> names;      // each sound once, by its name (its samples in sounds; none: -1 in found)
    std::vector<SoundData> sounds;
    std::vector<SoundHit> hits;
    std::vector<FlightParams> flight;    // kFlights for each frame of the clip (kFps a second), in turn
};
constexpr float kSoundPeak = 0.89f;      // (-1 dB)
// the game's sounds as loud as a video's: the headset plays them well under full scale (its own volume raises them; a
// first clip, 2026-12-02: the hum about -54 dB, a hit near the camera's player -20 dB at its loudest), so a clip has them
// 17 dB up: a near hit about -3 dB, the hum about -37 dB; anything louder brings the whole clip down to kSoundPeak
constexpr float kSoundGain = 7.f;
// each time an event is heard in the clip: its index in `times` (each event's replay time, in order) and the clip's
// moment the replay passed it, playing on (never across a pause, a cut or a jump back); heard again if watched again
struct Heard { size_t event; double at; };
std::vector<Heard> heard(const std::vector<Seen>& frames, const std::vector<float>& times);
bool playingOn(const Seen& a, const Seen& b);   // (two frames of a clip: the replay moved on between them, playing)
// the clip's sound: 48 kHz stereo, 16-bit, plan.seconds long (peak: its loudest sample before, 0..)
void mixSound(const SoundPlan& plan, std::vector<int16_t>& out, float* peak = nullptr);

// MY CLIPS (the owner, 2026-12-01: a clip should be "right there in the same viewer that you review the match ... for
// easier deleting"): beside each clip's video in the gallery, its recipe in the game's folder (clips/NAME.path: when,
// how long, its shape, the video's size and where it is, each frame's replay time and camera; clips/NAME.parp: the stretch
// of the match it shows, as MY REPLAYS saves one), so the viewer plays it again and DELETE takes away both
struct ClipInfo {
    int64_t savedAt = 0;      // seconds since 1970
    float seconds = 0;
    bool tall = false;
    int64_t bytes = 0;        // the video's size
    std::string media;        // the video: its place in the gallery (Android: a content URI) or its path (Windows)
};
bool savePath(const std::string& path, const ClipInfo& info, const std::vector<Seen>& frames);
bool loadPath(const std::string& path, ClipInfo& info, std::vector<Seen>* frames);   // (frames null: its info only)
std::vector<std::string> listClips(const std::string& dir);   // the clips' recipes (*.path), newest first

// the video file: frames of w x h RGBA (as glReadPixels gives them: the bottom row first)
class Encoder {
public:
    Encoder();
    ~Encoder();
    // withSound: a sound track too (CLIP SOUND: AAC, 48 kHz stereo), its samples given by sound() before the first frame
#ifdef __ANDROID__
    bool open(int fd, int w, int h, int fps, int bitrate, bool withSound = false);    // (fd: kept open by the caller until close)
#else
    bool open(const std::string& path, int w, int h, int fps, int bitrate, bool withSound = false);
#endif
    // the clip's sound (mixSound's), once, before the first frame; false: the clip is made without it (soundError: why)
    bool sound(std::vector<int16_t> pcm);
    const std::string& soundError() const { return soundErr_; }
    bool frame(const uint8_t* rgba, int64_t ptsUs);
    bool close();   // the file finished; false if anything failed
    const std::string& error() const { return err_; }
    std::string info() const;   // (the encoder's own words on what it takes: for the log)
    struct Impl;   // (each platform's own: clip_android.cpp, clip_win.cpp)
private:
    std::unique_ptr<Impl> impl_;
    std::string err_, soundErr_;
};

}  // namespace clip
