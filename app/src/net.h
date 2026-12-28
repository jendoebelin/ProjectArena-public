// Multiplayer for Project Arena (own protocol; not compatible with the original PC game).
// Every arena is a ROOM run by its host headset (host-authoritative simulation):
//   tank      two player slots (a human, the practice bot in slot 1, or empty); FOUR CORNERS: four (bots in the
//             empty ones when BOT FILLS IN)
//   waiting   up to 4 people in the holding area outside the tank: the last two players and anyone who joined;
//             they can JOIN QUEUE (max 2). When a match ends both players leave the tank and the queue goes in.
//   spectators any number, invisible to the players: in the lobby (overlord view) or near this arena
//   discovery : the host broadcasts BEACON on UDP 47777 every 0.5 s (room counts, score, clock)
//   members   : send INPUT (head / hands / triggers / avatar) every frame to the host; QUEUE to join / leave the queue
//   host      : steps Game with the two tank players' inputs; sends STATE (game + events) and ROOM (slots, waiting
//               players' poses and avatars, spectator positions) to every member and spectator
//   spectator : SPECTATE every 0.2 s to every host it hears, with where it is (lobby or near that arena)
// Online, the community relay (server/projectarena_relay.py) carries the same packets between virtual addresses.
#pragma once
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>
#include "game.h"
#include "send_settings.h"
#include "view_smooth.h"

struct LanGame {
    uint32_t ip = 0, session = 0;
    char name[17] = {};
    bool advanced = false, full = false;
    // 0.3.12 (network version 9): an EXPERIMENTAL room (expRoom: 0 DIAMOND, 1 FOUR CORNERS, 2 FIREBALL BLITZ), its players and teams, and
    // each team's score (four in FREE-FOR-ALL)
    bool experimental = false;
    int expRoom = 0, players = 2, teamMode = 0;
    int teamScores[4] = {0, 0, 0, 0};
    // MATCH OPTIONS (0.3.8 hosts; older ones: the defaults): shields off = HOTDOG, knuckle guards -1 as the rules say,
    // basic match time (0 = free play) and advanced round time (0 = none), seconds
    bool shields = true;
    int knuckleMode = -1;
    float matchTime = 180.f, roundTime = 0.f;
    int score0 = 0, score1 = 0, spectators = 0, waiting = 0, queued = 0, inTank = 0;
    float clock = 0;
    double seen = 0;
    uint32_t continues = 0;   // (0.3.13) the room was handed over from the host at this address (spectators follow it)
};

// One arena's people, as the host reports them.
struct RoomInfo {
    enum : uint8_t { WAITING = 2 };
    // THE FUSHIGI BALL seen by everyone waiting (0.3.33; the owner, 2026-12-23): a waiting player's own ball, out or not,
    // the hand holding it (-1: in the air), where it is and how it is turned. After INPUT's clock and after ROOM's
    // addresses, so older games stop before it. Looks only: it touches nothing
    struct Toy { bool on = false; int8_t held = -1; Vec3 pos; Quat q; };
    struct Member { uint32_t id = 0; uint8_t role = 0; int8_t queuePos = -1; uint8_t spot = 0; PlayerInput in; Toy toy; };
    struct Watcher { uint32_t id = 0; uint8_t where = 0; Vec3 pos; };   // where: 0 lobby (lobby space), 1 this arena
    uint32_t slot[kMaxPlayers] = {0, 0, 0, 0};   // member id in the tank; 0 = empty (or a bot, see botMask)
    bool bot = false;                   // slot 1 is the practice bot (two players)
    uint8_t botMask = 0;                // the slots the bots play (bit p); two players: 2 when `bot`
    bool isBot(int p) const { return (botMask >> p) & 1; }
    std::vector<Member> members;        // everyone in the room except the tank slots' poses (those are in STATE)
    std::vector<Watcher> watchers;
    // player names (REPORT / MUTE A PLAYER): the host, the tank, the waiting players and the spectators at this
    // arena. Sent after the rest of ROOM, so builds without it still read the packet.
    struct Name { uint32_t id = 0; char name[17] = {}; };
    std::vector<Name> names;
    const char* nameOf(uint32_t id) const { for (const Name& n : names) if (n.id == id) return n.name; return nullptr; }
    // online, hosts from 0.3.24 (MUTED PLAYERS): each person's virtual address on the community server (the relay's
    // own numbers, 10.x: no one's internet address), after the names. A guest and a spectator hear only the host
    // directly, so without them they could ask the server for the host's code alone (review 2026-11-21)
    struct Addr { uint32_t id = 0, vip = 0; };
    std::vector<Addr> addrs;
};

// SMOOTH PEOPLE WAITING (0.3.33; ASTROBLEEM, 2026-12-26: a friend's avatar "lower framerate outside tank only", both
// headsets at 90 fps): the people outside the tank come with ROOM, 15 times a second, and were drawn as each one came, in
// steps (the tank's players come every frame, or are blended by ViewSmooth). Each frame their heads, hands and FUSHIGI
// BALLS are blended from what was on screen when the latest ROOM came to where that says, over the usual spacing. A jump
// (another spot), a hand just seen or lost, and anyone new go straight there. Only what is drawn; nothing sent changes
struct RoomSmooth {
    struct Who { uint32_t id = 0; Pose from[3], to[3]; bool on[3] = {}; RoomInfo::Toy toyFrom, toyTo; };
    std::vector<Who> who;
    double at = 0;
    float dur = 1.f / 15;
    void reset() { who.clear(); }
    float alpha(double now) const { const double t = (now - at) / dur; return t <= 0 ? 0.f : t >= 1 ? 1.f : (float)t; }
    static Pose shown(const Who& w, int k, float t) { return ViewSmooth::mix(w.from[k], w.to[k], t); }
    static RoomInfo::Toy toyShown(const Who& w, float t) {
        RoomInfo::Toy v = w.toyTo;
        const Pose p = ViewSmooth::mix({w.toyFrom.q, w.toyFrom.pos}, {w.toyTo.q, w.toyTo.pos}, t);
        v.pos = p.p; v.q = p.q;
        return v;
    }
    void arrived(const RoomInfo& r, double now) {   // (a ROOM just read into r)
        const double since = now - at;
        const bool gap = who.empty() || since > 0.4;
        const float a = alpha(now);
        std::vector<Who> next;
        for (const RoomInfo::Member& m : r.members) {
            Who w;
            w.id = m.id;
            const Pose p[3] = {m.in.head, m.in.hand[0].grip, m.in.hand[1].grip};
            const bool on[3] = {m.in.headTracked, m.in.hand[0].tracked, m.in.hand[1].tracked};
            const Who* old = nullptr;
            if (!gap) for (const Who& o : who) if (o.id == m.id) old = &o;
            for (int k = 0; k < 3; ++k) {
                w.to[k] = w.from[k] = p[k];
                w.on[k] = on[k];
                if (!old || !on[k] || !old->on[k]) continue;
                const Pose s = shown(*old, k, a);
                if (ViewSmooth::within(s.p, p[k].p)) w.from[k] = s;
            }
            w.toyTo = w.toyFrom = m.toy;
            if (old && m.toy.on && old->toyTo.on) {
                const RoomInfo::Toy s = toyShown(*old, a);
                if (ViewSmooth::within(s.pos, m.toy.pos)) { w.toyFrom.pos = s.pos; w.toyFrom.q = s.q; }
            }
            next.push_back(w);
        }
        dur = gap ? 1.f / 15 : dur + (std::max(1.f / 30, std::min(0.15f, (float)since)) - dur) * 0.25f;
        who.swap(next);
        at = now;
    }
    void apply(RoomInfo& r, double now) const {   // (each frame: what to draw)
        const float a = alpha(now);
        for (RoomInfo::Member& m : r.members)
            for (const Who& w : who) {
                if (w.id != m.id) continue;
                m.in.head = shown(w, 0, a);
                for (int h = 0; h < 2; ++h) m.in.hand[h].grip = shown(w, h + 1, a);
                if (m.toy.on) m.toy = toyShown(w, a);
            }
    }
};

// The Crowd: fans following an online match on their phones (the crowd web app, through the relay). Cheers in the
// last half second, hype 0..100 and fans waving a flag, for each end; at = when it arrived (Net's clock).
struct CrowdInfo { int fans = 0, cheers[2] = {0, 0}, hype[2] = {0, 0}, waves[2] = {0, 0}; double at = -100; };

// A live match a spectator is subscribed to: the host's snapshots applied to a local Game (not simulated).
struct SpecMatch {
    uint32_t ip = 0;
    char name[17] = {};
    Game game;
    RoomInfo room;
    uint32_t lastSeq = 0, lastEventId = 0, lastRoomSeq = 0;
    double lastSeen = 0;           // its last room update or snapshot (it stays listed)
    double stateSeen = -1e9;       // its last new snapshot: a game being played (0.3.16: a room that only sends its
                                   // room updates is WAITING, not a LIVE MATCH)
    std::vector<uint8_t> state;
    bool fresh = false;
    RoomSmooth people;             // SMOOTH PEOPLE WAITING (0.3.33): those outside that arena's tank
    ViewSmooth smooth;             // SMOOTH VIEWS WHILE WAITING (0.3.26): what a spectator sees, between snapshots
    std::vector<GameEvent> events;   // new events since they were last taken
    CrowdInfo crowd;                 // its fans (The Crowd), as its host passes them on
};

// Bug reports go to the community server (same host and port as the relay, over TCP): "PABUG1\n", u32 length, text.
// Blocking with timeouts (call it off the render thread). err: a short upper-case reason on failure.
bool sendBugReport(const char* hostPort, const std::string& text, std::string& err);
// SOUND STUDIO (0.3.16): the community server's sound library over the same TCP port (blocking: off the render thread).
// The catalog: each sound's file name (Event__name.wav), size, SHA-256 (hex) and this player's own vote (-1, 0, 1).
struct LibSound { std::string file; uint32_t size = 0; std::string sha; int vote = 0; };
bool fetchSoundCatalog(const char* hostPort, const uint8_t key[16], std::vector<LibSound>& out, std::string& err);
bool fetchSound(const char* hostPort, const std::string& file, std::vector<uint8_t>& data, std::string& err);

class Net {
public:
    enum class Mode { Offline, Searching, Host, Client, Spectate };
    static constexpr int kMaxWaiting = 4, kMaxQueue = 4;   // (the queue: as many as the tank takes, 2 or 4)
    void init();
    void shutdown();
    void toggleLan();                 // Offline <-> LAN (search, then host or join): Y button / adb trigger
    void host();                      // lobby: host an arena (beacons with our name); we start in the tank
    // lobby: enter the arena hosted at ip. play: take the bot's place, or queue (JOIN ROOM: just wait outside)
    void join(uint32_t ip, bool play = true);
    void setBotFill(bool on) { botFill_ = on; }   // host: the practice bot plays a lone player (else they wait)
    // host: ROOM TALK: PRIVATE (owner, 2026-11-02, "fog of war"): spectators see the match but don't hear the room's
    // voices (the players and those waiting still do)
    // BALL LOOK-AHEAD (SETTINGS > GRAPHICS AND VIEW; off unless the player turns it on, owner 2026-11-05): not hosting,
    // the balls are drawn a round trip ahead and your throw leaves your hand at once (Game::lookAhead)
    void setLookAhead(bool on) { lookAhead_ = on; }
    void setToy(const RoomInfo::Toy& t) { localToy_ = t; }   // (THE FUSHIGI BALL, yours, while you wait: before exchange)
    bool lookAhead() const { return lookAhead_; }
    void setPrivateTalk(bool on) { privateTalk_ = on; }
    bool privateTalk() const { return privateTalk_; }
    bool botFill() const { return botFill_; }
    void leave();                     // back to practice vs bot (tells the other side)
    void spectate();                  // watch every live arena (leaves any room first)
    void queue(bool join);            // waiting: join / leave the arena's queue
    void forfeit();                   // in the tank: give up the match and go back to the room's waiting area
    std::vector<SpecMatch>& matches() { return matches_; }
    // a game being played there: a new snapshot in the last 3 s and not waiting for players (0.3.16; else WAITING)
    bool live(const SpecMatch& m) const { return now_ - m.stateSeen < 3.0 && m.game.match != MatchState::WaitingForPlayers; }
    int spectatorCount() const { return (int)spectators_.size(); }
    void setName(const char* name);
    const char* name() const { return name_; }
    void setAppVersion(const char* v);   // this build ("0.3.11"): told to the relay in HELLO, for its log
    static int versionNumber(const char* v);   // "0.3.20" -> 3020 (major * 1000000 + minor * 1000 + patch; "" -> 0)
    // STEADY UPDATES WHILE WAITING (0.3.26): whether the waiting area's and spectators' snapshot (30 a second) is due
    // at `now`; if so `last` steps on by a 30th of a second (from now when more than one behind)
    static bool slowStateDue(double now, double& last);
    // host: the oldest game among the match's players (FAIR MATCHES, Tunables::matchVersion); our own build and bots
    // have everything; not hosting: Tunables::kVerAll
    int matchVersion() const;
    uint32_t session() const { return session_; }
    std::vector<LanGame> games() const;   // hosts seen in the last 2 s
    const char* noticeText() const;       // short-lived banner ("PLAYER JOINED", "HOST LOST", ...) or null
    const char* latestVersion() const { return latest_; }   // the current release, as the relay says ("" = not told)
    // Player statistics, kept by the community server per player key (server/projectarena_relay.py KEY .. STATS).
    // The host names its two tank players (TANK) and reports each finished match between two people (MATCH);
    // anyone asks for a host's players' careers (requestStats) and reads the answer with statsFor.
    struct CareerStats {
        bool known = false;           // the server has (or will keep) stats for this player
        char name[17] = {};
        uint32_t matches = 0, wins = 0, throws = 0, onTarget = 0, hits = 0, blocks = 0, faced = 0, catches = 0;
        uint32_t returnHits = 0;      // of the hits: points scored by balls the player blocked or punched back
        float topSpeed = 0;           // m/s
    };
    using MatchStats = MatchTally;   // (game.h)
    void setStatsKey(const uint8_t key[16]) { std::memcpy(statsKey_, key, 16); keySent_ = false; }
    const uint8_t* statsKey() const { return statsKey_; }
    bool sendSoundVote(const std::string& file, int vote);   // SOUND STUDIO: -1, 0 (taken back), 1; sent once online
    bool pendingSoundVote(const std::string& file, int& vote) const;   // ... one still waiting to be sent
    // host, online, two people in the tank; score = points 0, points 1, rounds 0, rounds 1 (the other player confirms)
    // mode: Tunables::statsMode() (0 STANDARD, 1 HOTDOG, 2 custom, 3 LESSER, 4 HARDER): careers keep each mode apart as
    // well (0.3.8; LESSER and HARDER from THE EFFORT CARD, 0.3.30). modeOld: Tunables::statsModeOld(), the mode as
    // relays before 0.3.30 read it (0 the old standard, now LESSER; 1 HOTDOG; 2 anything else, STANDARD included)
    void reportMatch(int winner, const MatchStats st[2], const uint8_t score[4], int mode = 0, int modeOld = 2);
    void confirmMatch(int winner, const uint8_t score[4]);   // a tank player who is not the host: what it saw
    void requestMyStats();            // our own career: the answer is statsFor(kMyStats) (slot 0)
    void deleteMyStats();             // erase our statistics on the server
    // MOVE MY STATS (0.3.32): requestMoveCode asks the server for a code standing for our key (moveCodeText, good till
    // moveCodeUntil); sendMoveCode sends one typed in from another install: moveResult 0 = its key is in moveKey.
    // moveState: 0 nothing asked, 1 asking for a code, 2 sending one, 3 a code here, 4 refused, 5 no answer (an older
    // server), 6 the answer to a sent code (moveResult: 0 the key, 1 no such code, 2 too many tries)
    void requestMoveCode();
    void sendMoveCode(const char* code);
    int moveState() const;
    void moveReset() { moveState_ = 0; moveResult_ = -1; moveCode_[0] = 0; }
    const char* moveCodeText() const { return moveCode_; }
    double moveCodeUntil() const { return moveUntil_; }
    double moveNow() const { return now_; }
    int moveResult() const { return moveResult_; }
    void moveSetResult(int r) { moveResult_ = r; }
    void shotMoveCode(const char* c, int secs) { std::memcpy(moveCode_, c, 6); moveCode_[6] = 0; moveUntil_ = now_ + secs + 0.5; moveState_ = 3; }   // (pictures)   // (the game's own: 7 our own code, 8 applied)
    const uint8_t* moveKey() const { return moveKey_; }
    static constexpr uint32_t kMyStats = 0xFFFFFFFFu;
    void requestStats(uint32_t hostVip);
    // TRAINING's leaderboards (0.3.12, the relay's TRAIN / BOARDREQ / BOARD): a passed lesson's result goes out once
    // we are online with our key (queued until then); a board is asked for and its latest answer read
    void submitTraining(int lessonId, float seconds, int successes, int attempts);
    struct BoardRow { char name[17]; uint32_t value; };
    struct Board {
        int lesson = -1, kind = 0;     // lesson id (0: overall); 0 TIME (ms), 1 ACCURACY (tenths of a percent)
        std::vector<BoardRow> rows;
        int myPlace = 0, players = 0;  // (0: not on it)
        uint32_t myValue = 0;
        double at = 0;                 // when it came
    };
    void requestBoard(int lessonId, int kind);
    const Board* board(int lessonId, int kind) const;   // null: no answer yet
    void boardForPictures(const Board& b) { boards_.push_back(b); }   // (--selftest pictures of the page)
    bool statsFor(uint32_t hostVip, CareerStats out[2]) const;   // the latest answer for that host (false: none)
    uint32_t roomHostVip() const;
    // The Crowd (0.3.7): an online host tells the relay about its match every second (LIVE); the relay answers with
    // the fans' cheers (CROWD), which the host passes on to its room and spectators (MSG_CROWD).
    struct LiveInfo {
        uint8_t state = 0, score[4] = {0, 0, 0, 0}, nation[2] = {0, 0}, rgb[2][3] = {}, flags = 0;   // flags: 1 advanced, 2 bot
        float clock = 0;
        char name[2][17] = {};
        MatchStats st[kMaxPlayers];   // this match so far (for the fans' stats table; four players: all four)
        uint8_t round = 0, overtime = 0;
        // the flags byte also says: 4 HOTDOG (no shields), 8 free play, 16 knuckle guards on, 32 a round timer
        // FOUR PLAYERS (0.3.23: FOUR CORNERS and FIREBALL BLITZ on The Crowd's page): np 4, the room (2 FOUR CORNERS,
        // 3 FIREBALL BLITZ), its teams, and each player's name, country, colour, team, points, health and whether out
        uint8_t np = 2, room = 0, teamMode = 0, theOne = 0;
        char name4[kMaxPlayers][17] = {};
        uint8_t nation4[kMaxPlayers] = {}, rgb4[kMaxPlayers][3] = {}, team4[kMaxPlayers] = {}, health4[kMaxPlayers] = {};
        uint8_t out4[kMaxPlayers] = {};
        int16_t points4[kMaxPlayers] = {};
        // THE RULES (0.3.32, for the Discord channel of live arenas): two players: the room too (0 SQUARE, 1 DIAMOND),
        // and for both the rounds to win (ROUNDS), the match's or a round's time (s; 0 none) and THE EFFORT CARD's
        // level (Tunables::EFFORT_* + 1; 0 not said)
        uint8_t roundsToWin = 0, effort = 0;
        uint16_t timeSecs = 0;
    };
    void setLive(const LiveInfo& li) { live_ = li; liveSet_ = true; }
    // the fans of our room's match (host / client), or of the match at hostIp (spectator); null: none lately
    const CrowdInfo* crowd(uint32_t hostIp = 0) const;     // online: our room's host (ourselves when hosting); 0 = none
    void noticeLocal(const char* msg) { notice(msg); }
    uint32_t peerIp() const { return peerIp_; }
    float pingMs() const { return inRoom() ? lastPingMs_ : -1.f; }   // the latest round trip to the host / a player; -1 none
    // Online: the community relay makes the internet look like the LAN; addresses become virtual ones.
    bool goOnline(const char* hostPort);   // "host[:port]"; false if the address does not resolve
    void goOffline();
    bool online() const { return online_; }
    bool onlineReady() const { return online_ && vip_ != 0; }
    const char* serverName() const { return serverName_; }
    // a game on the network runs another protocol version (both headsets need the same build); 0 = none seen
    int otherVersion() const { return now_ - otherVerSeen_ < 3.0 ? otherVer_ : 0; }
    // Once per frame. `in` receives the two tank players' inputs to step the Game with (host / offline: in[0] is
    // the local player when we are in slot 0). Client: applies the host's snapshot to `g` and sends `local`.
    // Returns true when the caller should run Game::step (offline, or hosting with someone in the tank).
    // `in`: kMaxPlayers entries (g.np of them used)
    // `serviceOnly`: only the network's upkeep (packets read, the relay's pings, results and replies), no room or practice
    bool exchange(const PlayerInput& local, PlayerInput* in, Game& g, float dt, bool serviceOnly = false);
    // TRAINING (a lesson steps the game itself, without exchange): the relay session kept alive, its replies read. Until
    // 0.3.27 a lesson talked to nobody, the relay let the session go after 10 s, and the lesson's leaderboard (asked for
    // on its result card) said NO ANSWER (PICO's store review of 0.3.26, 2026-11-25)
    void service(Game& g, float dt);
    // the room we are in (host or client)
    bool inRoom() const { return mode_ == Mode::Host || mode_ == Mode::Client; }
    const RoomInfo& room() const { return room_; }
    int localSlot() const;            // 0 .. 3 in the tank; -1 waiting outside (or not in a room = 0 offline)
    int localIndex() const { int s = localSlot(); return s < 0 ? 0 : s; }
    bool localWaiting() const { return inRoom() && localSlot() < 0; }
    int localQueuePos() const;        // -1 not queued
    int localSpot() const;            // holding-area spot when waiting
    bool slotFilled(int p) const;     // a human or the bot is in tank slot p
    // spectators report where they are (blue markers): where 0 = lobby (pos in lobby space), 1 = near `watching`
    void setPresence(uint8_t where, const Vec3& pos, uint32_t watching) { presWhere_ = where; presPos_ = pos; presWatch_ = watching; }
    // Voice chat inside an arena room: frames go to the host, which forwards them to everyone else in that room
    // (the tank players, the waiting players and spectators standing at that arena). 40 ms of 16 kHz mu-law.
    static constexpr int kVoiceSamples = 640;
    enum : uint8_t { VOICE_PLAYER = 0, VOICE_WAITING = 1, VOICE_SPECTATOR = 2 };
    struct VoiceFrame { uint32_t speaker = 0; uint8_t role = 0; uint8_t data[kVoiceSamples]; };
    bool voiceZone() const { return inRoom() || (mode_ == Mode::Spectate && presWhere_ == 1 && presWatch_); }
    void sendVoice(const uint8_t* ulaw);
    std::vector<VoiceFrame>& voiceInbox() { return voiceIn_; }
    // Director cameras shared with a team: a spectator sends its set to every arena host it hears; hosts pass it to
    // their spectators; the app keeps a set only when the team name matches.
    void shareCameras(const char* team, const std::vector<uint8_t>& blob);
    bool takeCameras(char team[17], std::vector<uint8_t>& blob);
    // REPORT / MUTE A PLAYER: everyone else in our room, or at the arena a spectator stands at (role: VOICE_*)
    struct Person { uint32_t id = 0; char name[17] = {}; uint8_t role = 0; };
    // VOTE TO REMOVE (REPORT PLAYER): everyone in an arena room may vote to remove someone else from it; when more
    // than half of the other people in the room (and at least two) agree, the host removes them and turns them away
    // from that arena for the rest of its session (their session, address and name). The host can't be removed.
    bool voteKick(uint32_t target);   // false: not allowed (not in a room, the host, yourself, or already voted)
    bool hostKick(uint32_t target);   // the host removes someone from its arena at once (0.3.8; owner's decision)
    // MOVE PLAYERS (four players, owner 2026-10-30): the host swaps two corners (people or bots; their teams go with
    // the corner, THE ONE with the player) or makes a corner THE ONE (3 v 1). Either restarts the match
    bool hostSwap(int a, int b, Game& g);
    bool hostMakeOne(int corner, Game& g);
    // HOST HANDOFF (0.3.13, owner 2026-11-02: one headset going to sleep ended everyone's room). The host tells the room
    // who comes next (HEIRS, once a second: the people in it, longest there first, and their addresses). When the host
    // goes quiet for 5 s, or hands the room over (MAKE HOST, or LEAVE GAME with people still in it), the next one hosts
    // it from the latest snapshot and everyone else follows; the room keeps its name and rules. A match in progress
    // pauses and picks up where it was (balls back to their throwers, a 3 s countdown); if one of its players is gone,
    // it starts again, as whenever a player leaves. A host that wakes up to find its room moved on rejoins it.
    bool hostHandOff(uint32_t target, const Game& g);   // the host makes someone in the room the host; it stays, waiting
    bool inherited() const { return inherited_ && mode_ == Mode::Host; }   // hosting a room taken over (its rules)
    bool handingOver() const { return migrating_; }     // between hosts (the match is paused)
    // IDLE ROOMS (same request): a player whose headset sits still (no movement, no buttons) for 2 minutes leaves the
    // tank for the waiting area; a room where nobody has moved for 10 minutes closes, after a minute's warning.
    // Spectators don't keep a room open. (Tests shorten both.)
    void setIdleTimes(double away, double close) { awayAfter_ = away; idleClose_ = close; }
    void deafen(double seconds) { deafUntil_ = now_ + seconds; }   // (tests: our Wi-Fi drops; nothing arrives for a while)
    uint32_t hostSession() const { return mode_ == Mode::Host ? session_ : mode_ == Mode::Client ? peerSession_ : 0; }
    // a client: a snapshot from the host we follow now has come in (from JOIN or a new host: none yet)
    bool stateFromHost() const { return mode_ == Mode::Client && lastRecvSeq_ != 0; }
    int kickVotesNeeded() const;      // host: how many votes remove someone now (0 = too few people to vote)
    std::vector<Person> peopleHere() const;
    // MUTED PLAYERS (0.3.23): the community server's code for a person (by session id, as Person.id and a voice
    // frame's speaker), made for this player only (MUTECODE): the same person keeps it under a new name and address,
    // and nobody else's game gets the same one. 0: not known (yet), at home (no server), an older server, or either
    // player without a statistics key. askMuteCodes asks the server for the ones not known (each at most every 5 s)
    uint64_t muteCode(uint32_t session) const;
    void askMuteCodes(const std::vector<uint32_t>& sessions);
    // SEND MY SETTINGS (0.3.30; the owner, 2026-12-12: "a button that sends settings to a friend, so they can have one
    // of their saved settings slots the same as their friend without setting each individual"; to a player in the same
    // room, her choice over a share code): MY SAVES' numbers for a room (send_settings.h) to someone in our room, through
    // its host (MSG_SETTINGS). Only to a game that takes them: it says so in its JOIN and the host lists who does in its
    // HEIRS; older games say nothing, so they are never offered (and ignore the message). An offer that comes is passed
    // on once, at most one every 3 s and one every 10 s from the same person; nothing changes on the game that gets it
    // until its player chooses a slot or NO THANKS (main.cpp)
    struct SettingsOffer { uint32_t from = 0; char name[17] = {}; int room = 0; std::vector<int> fields; };
    std::vector<Person> settingsTakers() const;   // the others in our room whose game takes them (names as the room has them)
    bool sendSettings(uint32_t to, int room, const std::vector<int>& fields);   // false: not to them, or not now
    bool takeSettings(SettingsOffer& out);        // an offer for us (each taken once)
    std::string hereName() const;     // that room's name (its host's name; empty: none)
    bool peerConnected() const { return peerSeen_ > 0 && (now_ - peerSeen_) < 3.0; }
    Mode mode() const { return mode_; }
    const char* status() const;
    void sendState(const Game& g);    // host: the post-step snapshot to every member and spectator
    static size_t snapshotBytes(const Game& g);   // a STATE packet's size with a full event log (tests: the relay's 1200)
    // g's STATE read into another game, as a spectator's (tests); cut: bytes left off its end (an older host's snapshot)
    static bool snapshotInto(const Game& g, Game& into, size_t cut = 0);
    // a player's input sent to the host (INPUT) read back, or a waiting player's as ROOM sends it (tests)
    static bool inputInto(const PlayerInput& in, PlayerInput& into, bool waiting = false);
    struct SentEvent { uint32_t id; double t; GameEvent e; };

private:
    struct Member {                   // host: someone in the room (the host itself is one, local = true)
        uint32_t ip = 0, id = 0;
        double seen = 0;
        uint32_t lastSeq = 0;
        PlayerInput in;
        int8_t queuePos = -1;
        uint8_t spot = 0;
        bool stands = false;          // waiting on `spot`, theirs until they go into the tank or leave
        bool local = false;
        char name[17] = {};
        double active = 0;            // last moved or pressed something (IDLE ROOMS)
        Vec3 ref[3];                  // where head and hands were then
        uint8_t refButtons = 0;
        uint8_t refTracked = 0;       // ... which of head, left, right hand were tracked (bits 0-2)
        uint16_t moves[4] = {};       // diagnostics: what counted as moving since the last idle line (STIR_*)
        uint16_t lost = 0, found = 0; // ... head tracking lost / found since then
        bool back = true;             // (a room taken over: heard from since)
        float rttMs = -1;             // host: the round trip to this player, smoothed (-1: not measured yet)
        // HAND TIMES: their headset's clock against ours (its quickest input packets: the least delay), and when
        // their latest input was taken, on our clock (-1: they don't send their clock: older builds)
        double clockOff = 0, clockAt = 0, sampleAt = -1;
        bool clockSet = false;
        int ver = 0;                  // their game's version (0.3.20 = 3020; 0: before 0.3.20, which don't say)
        RoomInfo::Toy toy;            // THE FUSHIGI BALL they have out (0.3.33)
        bool takes = false;           // SEND MY SETTINGS: their game takes them (their JOIN says so; 0.3.30)
        double settingsAt = -100;     // ... when we last passed on an offer from them (one every 2 s)
    };
    struct Heir { uint32_t id = 0, ip = 0; char name[17] = {}; };
    void sendHeirs(uint32_t first = 0);
    void handOver(uint32_t target, bool stay);
    void promote(Game& g, bool oldStays, uint32_t oldIp, uint32_t oldId);
    void follow(const Heir& h);
    void nextHeir(Game& g);
    void arrived();
    void stepDown();                      // host -> no longer hosting: the room's state goes, our own settings come back
    void sendJoin(bool play);
    void dropRoom(const char* why);       // client: out of the room (and anything about who hosts it next)
    bool heirBeacon(uint32_t id, uint32_t ip, double since) const;   // that heir hosts a room we heard since then
    void closeRoom();
    std::vector<Heir> heirs_;             // client: who hosts next, in order
    std::map<uint32_t, uint32_t> addrOf_;     // online: each session's virtual address (from its packets; MUTECODE)
    std::map<uint32_t, uint64_t> muteCodes_;  // MUTECODE's answers, by virtual address
    std::map<uint32_t, double> muteAsked_;    // when each virtual address was last asked
    // SEND MY SETTINGS: who takes them (client: our host's HEIRS; the host: its members' JOINs), the offer that came for
    // us (until taken), the limits on offers coming in, and when we last sent one
    std::vector<uint32_t> takers_;
    SettingsOffer offerIn_;
    bool offerFresh_ = false;
    sendset::Gate offerGate_;
    double lastOfferSent_ = -100;
    void offerCame(const sendset::Offer& o);
    void learnAddrs(const RoomInfo& ri);      // addrOf_ from a host's ROOM (its people's virtual addresses, 0.3.24)
    uint8_t heirFlags_ = 0;               // 1 bot fills in, 2 private talk, 4 THE ONE takes turns, 8 THE ONE fixed
    char heirRoom_[17] = {};              // the room's name
    size_t heirAt_ = 0;
    bool migrating_ = false, inherited_ = false, resumed_ = false, ownTalk_ = false, ownBotFill_ = true, oneTurns_ = false;
    double migrateUntil_ = 0, resumeWait_ = 0, lastHeirs_ = 0, lastExchange_ = 0, lastClosingWarn_ = 0, lastIdleLog_ = 0;
    double promotedAt_ = 0;               // host: when we took the room over (0: we opened it)
    double scoutUntil_ = 0;               // client, woken up: looking for where our room went (its new host's beacon)
    double wokeAt_ = 0;                   // client: when we woke from sleep and asked our host to let us back in
    bool wokeAndHostThere();              // (woken up: keep asking a host that still announces its room)
    double migrateFrom_ = 0;              // client: when the handover began (beacons heard since then count)
    std::vector<Heir> heirRemoved_;       // client: the people the host removed (they stay out under the next host)
    uint32_t prevHost_ = 0;               // host: the room's previous host (beacons); client: the host we left
    uint32_t prevHostId_ = 0;
    char roomName_[17] = {};              // host: the room's name (its first host's)
    double awayAfter_ = 120.0, idleClose_ = 600.0;
    double deafUntil_ = 0;
    struct Spectator { uint32_t ip = 0, id = 0; double seen = 0; uint8_t where = 0; Vec3 pos; char name[17] = {}; };
    void sendTo(const void* d, int n, uint32_t ip, uint16_t port);
    void rawSend(const void* d, int n, uint32_t ip, uint16_t port);
    void relayHello();
    void notice(const char* msg);
    // host room logic
    Member* member(uint32_t id);
    int humans() const;
    bool inTank(uint32_t id) const { for (int p = 0; p < kMaxPlayers; ++p) if (id && slot_[p] == id) return true; return false; }
    int np_ = 2;                      // host: the tank's places this match (the game's players)
    int expRoom_ = 0;                 // host: its EXPERIMENTAL room (the status line names it)
    uint8_t wantBots() const;         // host: the slots the bots should play now
    void freeSpot(Member& m);
    void fillTank(Game& g);
    void rotate(Game& g);
    void compactTank(Game& g, bool reset, bool nextOne = true);   // (nextOne: THE ONE chosen again for a new match)
    void removeMember(uint32_t id, Game& g);
    void hostRoomInfo();              // rebuild room_ from the host's members
    void sendRoom();
    void sendIdleState(const Game& g);   // (an empty tank: which arena and rules this room has, twice a second)
    void listedRules(Game& g);           // (just joined: the room's arena and rules as its row in the list has them)
    void reject(uint32_t ip, const char* why);

    int sock_ = -1;
    Mode mode_ = Mode::Offline;
    double now_ = 0, searchStart_ = 0, lastBeacon_ = 0, peerSeen_ = 0, lastRoomSent_ = 0, rotateAt_ = 0, lastSlowState_ = 0, lastIdleState_ = 0;
    uint32_t peerIp_ = 0;                 // client: the host; host: unused
    char latest_[16] = {};
    uint8_t statsKey_[16] = {};
    char moveCode_[7] = {};               // MOVE MY STATS
    uint8_t moveKey_[16] = {};
    int moveState_ = 0, moveResult_ = -1;
    double moveAsked_ = 0, moveUntil_ = 0;
    bool keySent_ = false;
    double lastTank_ = 0;
    uint32_t statsHost_ = 0;
    CareerStats stats_[2];
    std::vector<std::vector<uint8_t>> trainQ_;   // TRAIN bodies waiting for the relay (and our key)
    std::map<std::string, int> soundQ_;          // SOUND STUDIO's votes waiting for the relay (and our key)
    std::vector<Board> boards_;
    void relaySend(uint8_t type, const void* body, int n);
    LiveInfo live_;
    bool liveSet_ = false;
    double lastLive_ = 0;
    CrowdInfo crowd_;                     // host / client: our room's fans
    static bool readCrowd(const uint8_t* p, const uint8_t* e, CrowdInfo& c, double now);
    uint32_t peerSession_ = 0;            // client: the host's session id: packets from anyone else are ignored
    uint32_t forfeit_ = 0;                // host: a tank player who gave up (handled on the next exchange)
    bool online_ = false;
    uint32_t serverIp_ = 0;               // network order
    uint16_t serverPort_ = 0;             // host order
    uint8_t token_[16] = {};
    uint32_t vip_ = 0;                    // our virtual address on the relay
    double lastHello_ = 0, lastRelayPing_ = 0, lastRelayHeard_ = 0, lastJoin_ = 0;
    bool botFill_ = true, joinPlay_ = true, joinRules_ = false, privateTalk_ = false;
    char serverName_[64] = {};
    int otherVer_ = 0;
    double otherVerSeen_ = -10;
    uint32_t seq_ = 0, lastRecvSeq_ = 0, lastRoomSeq_ = 0;
    uint32_t statRecv_ = 0, statLost_ = 0, statLate_ = 0;
    float pingAvg_ = -1;           // BALL LOOK-AHEAD: the round trip (ms), smoothed
    RoomSmooth people_;            // SMOOTH PEOPLE WAITING (0.3.33)
    ViewSmooth smooth_;            // SMOOTH VIEWS WHILE WAITING (0.3.26): the room as a viewer in its waiting area sees it
    bool lookAhead_ = true;        // (on by default from 0.3.21: owner, 2026-11-17, after a player's lag report; it was
                                   // off while it was tried, owner 2026-11-05)
    double stateAt_ = 0;           // when the latest snapshot came (Net's clock)
    double hostOff_ = 0;           // the host's game clock minus ours, from its quickest snapshot
    bool hostOffSet_ = false;
    float pingMin_ = 0, pingMax_ = 0, lastPingMs_ = -1;   // round trips (ms) since the last stats line; the latest
    double pingSum_ = 0, lastPingSent_ = 0;
    uint32_t pingN_ = 0;
    double statStart_ = 0;
    void resetStats() { statRecv_ = statLost_ = statLate_ = 0; pingSum_ = 0; pingN_ = 0; statStart_ = now_; }
    void countSeq(uint32_t seq) {
        if (lastRecvSeq_ && seq > lastRecvSeq_ + 1) statLost_ += seq - lastRecvSeq_ - 1;
        ++statRecv_; lastRecvSeq_ = seq;
    }
    void countSeqOf(uint32_t seq, uint32_t prev) {   // host: a player's input, against that player's last number
        if (prev && seq > prev + 1) statLost_ += seq - prev - 1;
        ++statRecv_;
    }
    uint32_t session_ = 0;
    std::vector<Member> members_;         // host
    struct Removed { uint32_t id = 0, ip = 0; char name[17] = {}; };
    std::vector<Removed> removed_;        // host: voted out of this arena for this session
    std::vector<std::pair<uint32_t, uint32_t>> kickVotes_;   // host: (target, voter)
    std::vector<uint32_t> myKickVotes_;   // the people we voted to remove (one vote each)
    uint32_t kickNow_ = 0;                // host: removed on the next exchange
    bool kickByHost_ = false;             // (by the host's own decision, not by a vote)
    void countKickVote(uint32_t target, uint32_t voter);
    uint32_t slot_[kMaxPlayers] = {0, 0, 0, 0};   // host: member id in each tank slot (0 = empty / bot)
    bool oneFixed_ = false;           // host: THE ONE's corner picked by the host (MOVE PLAYERS): it stays
    std::vector<uint32_t> queue_;         // host: queued member ids, front first
    RoomInfo::Toy localToy_;              // (THE FUSHIGI BALL, this player's own)
    RoomInfo room_;                       // host: built each frame; client: from ROOM packets
    std::vector<uint8_t> lastState_;
    std::deque<SentEvent> eventLog_;      // host: recent events, resent in every snapshot
    uint32_t nextEventId_ = 1, lastEventId_ = 0;
    std::vector<GameEvent> pendingEvents_;   // client: new events since the last frame
    std::vector<LanGame> games_;
    std::vector<Spectator> spectators_;   // host: who to stream to
    std::vector<SpecMatch> matches_;      // spectator: what we watch
    std::vector<VoiceFrame> voiceIn_;     // received voice, taken by the app each frame
    char camTeam_[17] = {};
    std::vector<uint8_t> camBlob_;
    uint32_t camFrom_ = 0;
    bool camFresh_ = false;
    void forwardVoice(uint32_t speaker, uint8_t role, const uint8_t* ulaw, uint32_t exceptIp, uint32_t exceptId);
    double lastSpectatePing_ = 0;
    uint8_t presWhere_ = 0;
    Vec3 presPos_;
    uint32_t presWatch_ = 0;
    char name_[17] = "QUEST";
    char app_[16] = {};
    mutable char status_[64] = {};
    char notice_[48] = {};
    double noticeUntil_ = 0;
};
