// Small mixer playing 16-bit PCM WAV clips from the game assets (audio/*.wav), plus voice chat.
// Output: AAudio on Quest, WASAPI (shared mode) on Windows; both run the same 48 kHz stereo float mixer.
#pragma once
#include <atomic>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "game.h"
#include "flight_sound.h"
#include "sound_levels.h"
#include "sound_shape.h"
#include "ima_adpcm.h"
#ifdef PA_MUSIC_OPUS
#include "arena_opus.h"
#endif

#ifdef __ANDROID__
#include <aaudio/AAudio.h>
#endif

class Audio {
public:
    bool init();
    void shutdown();
    void pause();
    void resume();
    // duck: a crowd sound (the ambience, The Crowd's, the round and match ends), turned down while someone talks;
    // shape: THE BALL'S WEIGHT, HEARD (sound_shape.h: lower, softer, into the arena echo; {}: as recorded)
    uint32_t asked = 0;   // (--releasecheck: how many sounds have been asked for, heard or not)
    void play(const std::string& clip, float gain = 1.f, float pan = 0.f, bool loop = false, bool duck = false,
              const SoundShape& shape = {});
    bool cue(const std::string& key, float gain = 1.f, float pan = 0.f, const SoundShape& shape = {});   // an events.txt sound by its name (false: none)
    // one looping clip at a volume that can change every frame (The Crowd's crowd sound); 0 stops it
    void setLoop(const std::string& clip, float gain, bool duck = false);
    // local: the listener's player index (HitPlayer names the victim, RoundEnd / MatchEnd the winner)
    // ours: the event is on the listener's side (they were hit, their team won); right: the listener's right, flat;
    // watching: the listener isn't playing in this match (the lobby's bots, spectating); how loud each sound plays,
    // playing or watching: sound_levels.h (a ball's sounds in a match at one level, whoever's ball and wherever)
    // shape: THE BALL'S WEIGHT, HEARD (0.3.30): the game gives one to a ball's own sounds with BALL SOUND BY SIZE on
    void onEvent(const GameEvent& e, const Vec3& listener, bool ours, const Vec3& right = {0, 0, 1}, bool watching = false,
                 const SoundShape& shape = {});
    // THE SWELL (0.3.30, sound_shape.h makeSwell): a ball growing; depth: how far it has grown (0 .. 1), echo: its send
    void playSwell(float depth, float gain, float pan, float echo = 0.f);
    // CLIP SOUND (0.3.28, clip.h): what onEvent plays for an event (its sound's name, how loud, where), without playing
    // it; a sound's samples (48 kHz, read once: the game's thread only); events.txt read (init does; a picture made on a
    // PC without the sound started needs it)
    bool eventSound(const GameEvent& e, const Vec3& listener, bool ours, const Vec3& right, bool watching, std::string& clip,
                    float& gain, float& pan);
    bool samples(const std::string& clip, std::vector<float>& out, int& channels);
    void loadEvents();
    void setVolume(float v) { volume_ = v < 0 ? 0 : v > 1 ? 1 : v; }   // master 0..1
    // GAME SOUNDS (0.3.27; the owner, 2026-11-28: "a setting in audio that allows for game sounds audio levels to be
    // adjusted by the player separate of the game music or all game audio"): the game's sounds (every clip, the ambience,
    // the balls in flight) 0..1, under the master volume; not the music, not voice chat
    void setSoundsLevel(float l) { soundsLevel_ = l < 0 ? 0 : l > 1 ? 1 : l; }
    // SOUND STUDIO (0.3.16): a sound from a file (the library's, downloaded) under a clip name of its own, and an event
    // (events.txt's key, e.g. "ShieldBreak") played with another clip while the studio is open; "" puts the event back
    bool loadFile(const std::string& clip, const std::string& path);
    void setOverride(const std::string& key, const std::string& clip);
    void clearOverrides() { override_.clear(); }
    std::string officialClip(const std::string& key) const {   // events.txt's clip for an event ("" none)
        auto it = eventMap_.find(key);
        return it == eventMap_.end() ? std::string() : it->second;
    }
    // voice chat (16 kHz mono): capture through a second, input stream (Quest: needs RECORD_AUDIO); each speaker's
    // frames go through a small jitter buffer and are mixed into the output
    bool startCapture();
    void stopCapture();
    bool capturing() const { return capOn_; }
    int readCapture(int16_t* out, int max);   // 16 kHz samples captured since the last call
    void pushVoice(uint32_t speaker, const int16_t* pcm, int n, float gain, float pan);
    // BALL IN FLIGHT (0.3.24, flight_sound.h): up to kFlights balls that can hurt you, heard as they fly; the game sets
    // each one every frame (a gain of 0: silent). level: SETTINGS > VOICE AND MUTES > BALL SOUND (0 off)
    static constexpr int kFlights = 4;
    void setFlight(int slot, const FlightParams& f) {
        if (slot < 0 || slot >= kFlights) return;
        std::lock_guard<std::mutex> lk(mu_);
        flights_[slot].want = f;
    }
    void setFlightLevel(float l) { flightLevel_ = l < 0 ? 0 : l > 1 ? 1 : l; }
    // all of them silent (they fade out): when the game stops drawing frames (the headset's session not running), so a
    // ball's last whoosh doesn't go on with no game to update it (review 2026-11-21)
    void silenceFlights() {
        std::lock_guard<std::mutex> lk(mu_);
        for (FlightSynth& f : flights_) f.want = FlightParams{};
    }
    // MUSIC (0.3.24; the owner, 2026-11-21: background music, on in the menu, off in the game unless chosen; "even lower"
    // than the first try): an IMA ADPCM WAV asset (ima_adpcm.h; 24 or 48 kHz), read in the background, decoded a block at
    // a time as it plays, looped at `level` while wanted and faded in and out over about a second; under voices as the
    // crowd was (CROWD UNDER VOICES); 0: silent. The master volume on it as on everything
    void loadMusic(const std::string& asset);
    void setMusicLevel(float level) { musicWant_ = level < 0 ? 0 : level > 1 ? 1 : level; }

private:
    std::vector<uint8_t> musicFile_;          // the WAV, as read (musicWav_ points into it)
#ifdef PA_MUSIC_OPUS
    arena_music::OpusPlayer musicOpus_;       // (the same, as Opus: whichever of the two was read)
    bool musicFrame(float& l, float& r) { return musicOpus_.ready() ? musicOpus_.frame(l, r) : musicPlay_.frame(l, r); }
#else
    bool musicFrame(float& l, float& r) { return musicPlay_.frame(l, r); }
#endif
    ima::Wav musicWav_;
    std::atomic<bool> musicReady_{false};
    std::atomic<float> musicWant_{0.f};
    std::thread musicThread_;
    float musicGain_ = 0;                     // (the mixer's own: its level now, and where it plays)
    ima::Player musicPlay_;
    FlightSynth flights_[kFlights];
    HighShelf warm_;              // WARMER (0.3.27): the game's sounds, before the music and voices (the mixer's own)
    std::vector<float> sfx_;      // (the game's sounds, mixed apart each block)
    std::atomic<float> flightLevel_{1.f};
    struct Clip { std::vector<float> samples; int channels = 1; };   // 48 kHz
    struct Voice { const Clip* clip; size_t pos; float gainL, gainR; bool loop; bool duck = false; VoiceShape sh = {}; };
    // THE ARENA ECHO (0.3.30, sound_shape.h): the shaped voices' sends, mixed with the game's sounds (the mixer's own)
    ArenaEcho echo_;
    std::vector<float> echoIn_;
    // CROWD UNDER VOICES (owner, 2026-11-10: the crowd drowned a conversation): while anyone else's voice plays, the
    // crowd sounds go down to kDuck, quickly, and come back smoothly once nobody has spoken for kDuckHold
    static constexpr float kDuck = 0.32f, kDuckHold = 0.6f, kDuckAttack = 0.08f, kDuckRelease = 0.5f;
    float duck_ = 1.f, duckHold_ = 0.f;   // (the mixer's own: its thread only)
    const Clip* get(const std::string& name);
    void mix(float* out, int frames);                 // 48 kHz stereo float, interleaved
    void captured(const int16_t* in, int frames);     // 48 kHz mono from the microphone
    std::map<std::string, Clip> clips_;
    std::vector<Voice> voices_;
    std::mutex mu_;
    std::map<std::string, std::string> eventMap_;
    std::map<std::string, std::string> override_;   // SOUND STUDIO's choices: event key -> clip
    const std::string* clipFor(const std::string& key) const;   // the event's clip: the studio's choice, else events.txt's
    std::atomic<float> volume_{0.8f};
    std::atomic<float> soundsLevel_{1.f};   // (GAME SOUNDS)
    std::atomic<bool> outOn_{false}, capOn_{false}, paused_{false};
    std::mutex capMu_;
    std::vector<int16_t> cap_;               // 16 kHz captured samples
    int capPhase_ = 0, capAcc_ = 0;
    struct VoiceQ { std::deque<int16_t> q; float frac = 0; bool playing = false; float gainL = 1, gainR = 1; int idle = 0; };
    std::map<uint32_t, VoiceQ> vq_;
#ifdef __ANDROID__
    AAudioStream* stream_ = nullptr;
    AAudioStream* in_ = nullptr;
    static aaudio_data_callback_result_t cb(AAudioStream*, void* user, void* data, int32_t frames);
    static aaudio_data_callback_result_t inCb(AAudioStream*, void* user, void* data, int32_t frames);
#else
    std::thread outThread_, capThread_;
    std::atomic<bool> stopOut_{false}, stopCap_{false};
    void outLoop();
    void capLoop();
#endif
};
