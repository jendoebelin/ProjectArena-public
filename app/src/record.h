// RECORD MY MATCHES the matches this headset plays, frame by frame, for tuning the practice
// bot from real play (tools/analyze_play.py). Off unless the player turns it on (MENU > MY STATS); the files stay on
// the headset (files/recordings, the newest kKeep kept) and leave it only if the player sends one.
// Only the player's own motion is kept: an opponent who is a person appears only as their ball and the game's events;
// a bot opponent's motion is kept too (it is not a person).
// File (little-endian): "PAREC1", then the header, then records, each starting with a tag byte:
//   header: u8 local player, u8 opponent is a bot, u8 bot level, u8 MATCH MY LEVEL on, f32 its level then,
//           u8 Advanced, u8 shields, i8 knuckle mode, u8 TRAINING's lesson (its id; 0: none, and before 0.3.12),
//           f32 match time, f32 round time, char[16] game version
//   'F' a step: f32 game time, f32 step length, u8 match state, u8 score[2]; per player: u8 motion kept, and if so
//       head (pos xyz, quat xyzw), per hand (pos, quat, trigger, squeeze, u8 tracked: 1, or 3 a bare hand from 0.3.29);
//       per player's ball: u8 state,
//       i8 instigator, pos, vel, spin, f32 scale, u8 charged, i8 held hand
//   'E' an event of that step: u8 type, i8 player, i8 hand, i8 ball, pos, f32 value
//   'X' the end: f32 game time
#pragma once
#include <cstdio>
#include <string>
#include <vector>
#include "game.h"

struct RoomInfo;   // (net.h)
namespace rec {

constexpr int kKeep = 20;              // recordings kept (the oldest go first)
constexpr float kMaxSeconds = 900.f;   // one recording ends after 15 minutes of play (about 25 MB)

struct Meta {
    int local = 0;
    const char* version = "";
    int lesson = 0;    // TRAINING: the lesson played (its id)
};

class Recorder {
public:
    ~Recorder() { close(); }
    bool active() const { return fp_ != nullptr; }
    bool begin(const std::string& path, const Game& g, const Meta& m);   // false: the file can't be written
    void frame(const Game& g, float dt);                                 // after each step: the step and its events
    void end(const Game& g);
    const std::string& path() const { return path_; }

private:
    void close();
    std::FILE* fp_ = nullptr;
    std::string path_;
    int local_ = 0;
    bool keepOpp_ = false;
    float seconds_ = 0;
};

// A recording read back (TRAINING's tutorial videos replay one): each step's players and balls, and its events
struct Replay {
    struct BallAt { BallState state; int instigator, heldHand; Vec3 pos, vel, spin; float scale; bool charged; };
    struct Frame {
        float t = 0;
        MatchState match = MatchState::WaitingForPlayers;
        bool kept[2] = {false, false};   // that player's motion is in it
        PlayerInput in[2];
        BallAt ball[2];
        std::vector<GameEvent> events;
    };
    int local = 0, lesson = 0;
    std::vector<Frame> frames;
    bool load(const uint8_t* data, size_t size);   // false: not a recording (or cut short before its first step)
};

// the recordings in `dir` beyond the newest `keep` are deleted (names sort by time: match_YYYYMMDD_HHMMSS.par)
void prune(const std::string& dir, int keep);

// REPLAYS (0.3.28; docs/PLAN_AFTER_LAUNCH.md item 16; the owner, 2026-11-30 and 12-01): the match a player just played
// in a hosted room, kept on their headset, in memory, when they have REPLAYS on (off by default), to watch after it:
// every player as this headset drew them (App::viewIn), their looks and names, the balls, the score and the game's
// events. Never voice. Only a match this headset's player played in, where every player is a person, in a hosted room:
// never practice, TRAINING, a bot, waiting or watching (keepable). Kept from its start (turned on mid-match, from the
// next one). Erased quickly (the owner: "the replay should be erased or overwritten quickly"): when this player's next
// kept match starts, kForgetSeconds after it ended, on leaving the room, or REPLAYS turned off. Out of the tank after it
// (the queue's turn: waiting) it stays, to watch.
// (prop, rope: a bot's AIR GUITAR guitar and THE ROPE's rope, 0-255 of the way in; the owner, 2026-12-01: "the replay
// shows the bot with a guitar but it didn't play with the guitar": the live bot's was drawn on the replay's)
// (bare: BARE HANDS, 0.3.29, a hand playing without its controller: the replay draws none in it. Saved in the hands
// byte's bits 2-3, which older builds skip)
struct KeptPlayer { Pose head; Pose grip[2]; float trigger[2] = {0, 0}, squeeze[2] = {0, 0}; bool tracked[2] = {false, false};
                    bool bare[2] = {false, false}; uint8_t prop = 0, rope = 0;
                    uint8_t ctl = 0; };   // (ctl: the kind of controller, ctl_kinds.h, in the hands byte's bits 4-7)
struct KeptFrame {
    float t = 0;                                  // seconds from the match's start
    MatchState match = MatchState::InProgress;
    float roundClock = 0;
    uint8_t score[kMaxPlayers] = {};
    KeptPlayer pl[kMaxPlayers];
    Replay::BallAt ball[kMaxPlayers];
    uint32_t event0 = 0, eventN = 0;              // its events: events[event0 .. event0 + eventN)
};
struct KeptMatch {
    int np = 2, local = -1;                       // the match's players; this headset's (-1: it watched)
    AvatarDesc look[kMaxPlayers];
    char name[kMaxPlayers][17] = {};
    std::vector<KeptFrame> frames;
    std::vector<GameEvent> events;
    bool over = false;                            // it reached its end (MatchEnd)
    bool withBots = false;                        // a bot played in it (RECORD MY BOT PLAY turned off: it goes)
    bool bot[kMaxPlayers] = {};                   // which players were bots (drawn as the match had them, not the room now)
    int arenaKind = -1;                           // the room it was played in (ARENA_*) and its rules, as at its start:
    Tunables rules;                               //  its replay is drawn there, whatever the room is now
    float seconds() const { return frames.empty() ? 0.f : frames.back().t; }
    PlayerInput input(size_t frame, int p) const;   // that player at that frame, as drawn (their look included)
    // ... u (0-1) of the way to the next frame: head and hands blended (smooth at any picture rate); a hand found or
    // lost between the two as at the first
    PlayerInput inputAt(size_t frame, float u, int p) const;
};
constexpr float kKeepHz = 45.f;          // frames kept a second (a 3-minute match: about 6 MB)
constexpr float kForgetSeconds = 300.f;  // the match just played is erased this long after its end (if not sooner)
// whether a match may be kept now: REPLAYS on, in a hosted room, playing in it (not waiting or watching), not TRAINING,
// and every player in it a person. botsToo (RECORD MY BOT PLAY; SPEKKIOCT, through the owner, 2026-12-01: "he would want
// his bot match recorded also for replay"): a match with bots in it too, in a room or in practice (never TRAINING)
bool keepable(bool replaysOn, bool inRoom, bool playing, bool training, const Game& g, bool botsToo = false);
class Keeper {
public:
    // each frame, after the game's step. on: REPLAYS on and in a hosted room (off, or out of the room: what was kept
    // goes at once). keep: this match may be kept now (keepable): a match that stops being keepable (its player out to
    // wait, a bot in a player's place) ends there, what was played kept as the match just played. local: this
    // headset's player (-1: not playing); drawn: each player as drawn; names: each player's (null: none)
    void step(const Game& g, bool on, bool keep, int local, const PlayerInput* drawn, const char* const* names);
    bool keeping() const { return active_; }
    const KeptMatch* current() const { return active_ && !cur_.frames.empty() ? &cur_ : nullptr; }
    const KeptMatch* last() const { return last_.frames.empty() ? nullptr : &last_; }   // the match just played
    float endedAt() const { return endedAt_; }   // (game time: which match just played this is)
    float forgetIn(float now) const { return last_.frames.empty() ? 0.f : std::max(0.f, endedAt_ + kForgetSeconds - now); }
    void clear() { cur_ = KeptMatch{}; last_ = KeptMatch{}; active_ = false; }
private:
    void finish(bool over, float now);
    KeptMatch cur_, last_;
    bool active_ = false;
    float start_ = 0, nextFrame_ = 0, endedAt_ = 0;
};

// The hosted room's side (main.cpp replayStep, each frame; here so the room test runs it on real Net nodes): on and
// keep for Keeper::step, the room's own bot fill counted as a bot (RoomInfo::botMask), and each player's name as the
// room has them (this headset's own: localName; a bot's: BOT). botsToo (RECORD MY BOT PLAY): bots kept too, and out of
// a room practice (localSlot: the player's own slot there, -1 when not playing)
struct RoomKeep { bool on = false, keep = false; const char* names[kMaxPlayers] = {}; };

// MY REPLAYS (0.3.28, the plan's step 2; the owner, 2026-12-01: "go ahead with MY REPLAYS"): a kept match saved on this
// headset, in the game's folder (replays/, a file a match, replay_YYYYMMDD_HHMMSS.parp; starred: ..._star.parp). The file:
// "PAREPL", its version, what MY REPLAYS' list shows, the room (MY SAVES' numbers for its rules), each player's look field
// by field, the frames and the events, "END!". Every value written one by one: files saved now read in later versions
struct SavedInfo {
    int64_t savedAt = 0;               // seconds since 1970
    float seconds = 0;
    int np = 2, local = -1, arenaKind = -1;
    char name[kMaxPlayers][17] = {};
    uint8_t score[kMaxPlayers] = {};   // at its end
    bool withBots = false, over = false;
};
struct SavedRoom { bool experimental = false; int expRoom = 0, players = 2; std::vector<int> rules; };
bool saveMatch(const std::string& path, const KeptMatch& m, int64_t savedAt, const SavedRoom& room);
bool loadMatch(const std::string& path, KeptMatch& m, SavedRoom& room, SavedInfo& info);   // (m.rules: the caller's)
bool readInfo(const std::string& path, SavedInfo& info);   // (its first part only: for the list)
std::vector<std::string> listSaved(const std::string& dir);   // the files' names, newest first
// (the owner, 2026-12-01, of the storage: "2": only the matches you save, up to 5, the starred ones among the 5)
void pruneSaved(const std::string& dir, int keep);            // the oldest not starred deleted until no more than `keep`
bool roomToSave(const std::string& dir, int keep);            // fewer than `keep` saved, or one not starred to make room
RoomKeep roomKeep(bool replaysOn, bool inRoom, int localSlot, bool spectating, bool training, const RoomInfo& rm,
                  const char* localName, const Game& g, bool botsToo = false);
}  // namespace rec
