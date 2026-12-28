// Project Arena gameplay simulation (platform independent; unit-tested on desktop by tests/test_game.cpp).
#pragma once
#include <cstdint>
#include <memory>
#include <vector>
#include "math3d.h"

// collision tag bits (match tools/build_open_assets.py)
enum : uint32_t { TAG_ARENA = 1, TAG_RETURN = 2, TAG_FOUL = 4, TAG_TEAM0 = 8, TAG_TEAM1 = 16,
                  TAG_TEAM2 = 32, TAG_TEAM3 = 64,   // (2, 3: the FOUR CORNERS players' zones)
                  TAG_SIDE_WALL = 128,              // (0.3.22, BOUNCES: DIAMOND's side walls, diamondCollision())
                  TAG_GUTTER = 256 };               // (0.3.27, THE GUTTER: its facets, gutterStrips())
// up to four players (FOUR CORNERS, 0.3.12); every other mode is two (slots 0 and 1)
constexpr int kMaxPlayers = 4;
// FOUR CORNERS' teams: everyone for themselves; partners in opposite corners (0 with 1, 2 with 3); THE ONE alone
enum : int { TEAMS_FFA, TEAMS_2V2, TEAMS_3V1 };

struct CollisionTri {
    Vec3 a, b, c, n; uint32_t tags;
    Vec3 mid; float rad = -1.f;   // a sphere around it (Game::setArena): balls far from it skip the exact test
};
// The arena's collision as the game uses it (Game::setArena), shared by every copy of the game (the bot plays its
// tryouts out on copies): the triangles, and a grid of 1 m cells listing the triangles within kPad of each, so a ball
// (its radius at most 0.3 m) tests only those around it.
struct ArenaData {
    static constexpr float kCell = 1.f, kPad = 0.45f;
    std::vector<CollisionTri> tris;
    Vec3 lo;
    int n[3] = {0, 0, 0};
    std::vector<uint32_t> first;   // per cell (x fastest, then y, z): its first entry in `items`; one more at the end
    std::vector<uint16_t> items;   // triangle indices
    // each entry's plane (n, and dot(n, a point of it)), beside it: a ball further from the plane than its radius can't
    // touch the triangle, and most of a cell's aren't near it (0.3.33: a throw's aim search, 6.5 ms in THE DIAMOND on a
    // Quest 3, missed a frame). A triangle with no area: n 0, so always tested
    struct Plane { Vec3 n; float d; };
    std::vector<Plane> planes;
};
// arena.col (tools/build_open_assets.py): "SCOL", the triangle count (u32), then per triangle 9 floats and tags (u32).
// Empty when the data isn't one (wrong magic, cut short).
std::vector<CollisionTri> parseCollision(const uint8_t* data, size_t size);
// THE GUTTER (0.3.27, Tunables::gutter): its facets in an arena (ARENA_CLASSIC, ARENA_DIAMOND, ARENA_CORNERS and
// ARENA_FOURCORNERS; FIREBALL BLITZ's none: its fireballs fly in fireSub, not the arena's collision), radius
// `radius`: each a strip along the court from x0 to x1, its edges a and b across it (at x = 0) and its normal into the
// room. The SQUARE's foul zones get their own, tagged as the zone, 5 cm inside (as the zone's slab); drawn: not those
struct GutterStrip { Vec3 a, b, n; float x0, x1; uint32_t tags; Vec3 dir{1, 0, 0}; };   // (dir: along it; a, b at 0 along it)
std::vector<GutterStrip> gutterStrips(int arenaKind, float radius);
// The EXPERIMENTAL arenas (owner, 2026-10-29), Basic's rules in both:
// DIAMOND (the owner's drawing, the default): the classic court rolled 45 degrees along its length, as 2017
// reviews of an earlier VR court game describe a mode ("turns the long rectangular arena 45 degrees, making it more of a diamond shape"; the
// files we have hold no such room). 19 m long; its end a square as wide as the court (4.96 m, from arena.col), turned
// so its corners are straight up, down and to each side, 3.5 m from its centre (owner, 2026-10-29: the one she played was squared
// off, every side as far as the court is wide; the court's own 4.96 x 3.88 m end, rolled, left one side 0.8 m short).
// The end's centre 1.2 m over the platforms' tops (y = 0): no flat floor, the two lower walls meet in a V under your
// feet. The players on round floating platforms at their usual start, which the ball goes through (it comes up at you
// from below; tun.solidPlatforms makes them solid); the ends are the back walls. No foul zone (owner, 2026-10-29): the
// foul line still recharges your ball and resets your shot clock, and a short throw still comes home.
// CORNERS: a square room turned 45 degrees, 5 m tall, its corners 9.5 m out from
// the centre (x = -/+9.5 behind the players, z = -/+9.5 to the sides); the players on round floating platforms
// (2.4 m across, their tops at y = 0) at their usual start, the room's floor 1 m below them (3 m until 0.3.13: players
// felt they threw down from a height) and its ceiling 4 m above.
// The ball bounces off everything, the floor below included (it can come up at you); your platform is your foul
// zone; the corner walls behind each player (x beyond -/+7.1) are its back wall (TAG_RETURN).
namespace exparena {
constexpr float kCorner = 9.5f, kFloor = -1.f, kCeiling = 4.f, kPlatformR = 1.2f, kPlatformThick = 0.15f, kBackX = 7.1f;
constexpr float kFoulLineX = 5.8f;   // the platform's front edge: past it a throw recharges the ball
// CORNERS; four: FOUR CORNERS (a platform in each corner, the ball through them, no foul zone, every corner a back wall)
std::vector<CollisionTri> collision(bool four = false);
constexpr float kRollLen = 9.5f, kRollW = 4.96f, kRollH = 4.96f, kRollCY = 1.2f;   // DIAMOND: ends at x = -/+9.5; the end (square); its centre height
constexpr float kRollReach = (0.5f * kRollW + 0.5f * kRollH) * 0.70710678f;   // the end's corners: this far up, down and to the sides
// FIREBALL BLITZ (0.3.13; a tester's idea, the owner's design): a regular octagon, its floor level with yours (y = 0),
// kOctH tall, its walls kOctMargin behind the players. The players stand evenly round a ring, its radius by how many are
// still in (four 6 m, three 4.8 m, two 3.5 m: the room closes in as players are knocked out)
constexpr float kOctH = 3.5f, kOctMargin = 1.5f;
inline float octRing(int n) { return n >= 4 ? 6.f : n == 3 ? 4.8f : 3.5f; }
void diamondEnd(Vec3 v[4]);   // the end's corners (x = 0), round in order: the classic end rolled 45 degrees
std::vector<CollisionTri> diamondCollision(bool solidPlatforms = false);
}
enum : int { ARENA_CLASSIC, ARENA_CORNERS, ARENA_DIAMOND, ARENA_FOURCORNERS, ARENA_OCTAGON };
// the EXPERIMENTAL rooms (Tunables::expRoom): DIAMOND for two; FOUR CORNERS and FIREBALL BLITZ for up to four
enum : int { ROOM_DIAMOND, ROOM_CORNERS, ROOM_BLITZ, kRooms };
// BALL FEEL (Tunables::ballFeel): CORE SOLID (a lit core inside the plasma), GLOW TRUE SIZE (its outside where it hits;
// otherwise drawn 25% wider), SPIN VISIBLE (it turns with its real spin as it flies), WEIGHT HEAVY (a held ball trails
// the hand a little; the controller hums as you swing it). The owner's pick, the default: glow core, the rest on
enum : int { BALL_CORE = 1, BALL_TRUE = 2, BALL_SPIN = 4, BALL_WEIGHT = 8, BALL_FEEL_ALL = 15,
             BALL_FEEL_DEFAULT = BALL_TRUE | BALL_SPIN | BALL_WEIGHT };
inline bool fourPlayerRoom(int expRoom) { return expRoom == ROOM_CORNERS || expRoom == ROOM_BLITZ; }

struct Tunables {
    // ---- rule set. Basic = BeginnerBrawlActivityBP (the activity spawned by l_courtside_00); Advanced = BrawlActivityBP.
    //   Basic:    3 minute match, sudden death overtime on a tie, permanent knuckle guard deflectors,
    //             shield breaks on hit, recharge by throwing, aim assist medium
    //   Advanced: best of 3 rounds, each round first to 4 points, no time limit, shield breaks on hit,
    //             recharge by throwing, aim assist low
    bool advanced = false;
    bool experimental = false;   // the rules ask for an EXPERIMENTAL arena (Basic's rules there); Game::useArena loads it
    int expRoom = 0;             // which: ROOM_* (0 DIAMOND, 1 CORNERS, 2 FIREBALL BLITZ)
    bool solidPlatforms = false; // DIAMOND: the ball bounces off the platforms (default: through them, owner 2026-10-29)
    float basicMatchTime = 180.0f;
    int advancedPointsToWin = 4, advancedRoundsToWin = 2;
    // ---- MATCH OPTIONS (the host's, 0.3.8; owner's design 2026-10-21). shields false = HOTDOG MODE (the community's
    // name for playing without shields). knuckleMode -1 = as the rules say (Basic on, Advanced off), 0 off, 1 on.
    // basicMatchTime 0 = FREE PLAY: no clock and no winner, play on. advancedRoundTime 0 = no limit; otherwise each
    // round ends at time: more points wins the round, a tie goes to sudden death (the next point wins it).
    bool shields = true;
    int knuckleMode = -1;
    float advancedRoundTime = 0.0f;
    bool knuckleGuards() const { return knuckleMode < 0 ? !advanced : knuckleMode != 0; }
    bool freePlay() const { return !advanced && basicMatchTime <= 0.f; }
    bool timed() const { return advanced ? advancedRoundTime > 0.f : basicMatchTime > 0.f; }
    // statistics are kept by mode: 0 STANDARD (the rules as they come, at the STANDARD effort), 1 HOTDOG (no shields,
    // any other options), 2 custom (other options), 3 LESSER and 4 HARDER (THE EFFORT CARD, 0.3.30: the rules as they
    // come at that effort; LESSER is the standard as it was to 0.3.29, so its records are the standard's so far)
    // 5 CLASSIC (the owner, 2026-12-21: the reference game's rules as one level; a relay without it files it custom)
    enum { MODE_STANDARD = 0, MODE_HOTDOG = 1, MODE_CUSTOM = 2, MODE_LESSER = 3, MODE_HARDER = 4, MODE_CLASSIC = 5 };
    int statsMode() const {
        if (!shields) return MODE_HOTDOG;
        const bool format = knuckleGuards() == !advanced && (advanced ? advancedRoundTime <= 0.f : basicMatchTime == 180.0f) &&
                            foulMove() == 0.f && !maidenNow() && (!advanced || roundsToWinNow() == 2) && shieldSizeNow() == 0;
        if (!format) return MODE_CUSTOM;
        const int e = effortNow();
        return e == EFFORT_STANDARD ? MODE_STANDARD : e == EFFORT_LESSER ? MODE_LESSER : e == EFFORT_HARDER ? MODE_HARDER
             : e == EFFORT_CLASSIC ? MODE_CLASSIC : MODE_CUSTOM;
    }
    // ... as games to 0.3.29 counted it (MATCH's first mode byte, read by a server that knows no other: 0 the rules as
    // they were, now LESSER, 1 HOTDOG, 2 anything else)
    int statsModeOld() const {
        if (!shields) return 1;
        // (knuckle guards count by what is in play: "off" chosen in Basic and then Advanced picked is Advanced's own rule)
        const bool std_ = knuckleGuards() == !advanced && (advanced ? advancedRoundTime <= 0.f : basicMatchTime == 180.0f) &&
                          perStrike() == speedIncreasePerStrike &&   // (STRIKE SPEED other than REGULATION: custom)
                          foulMove() == 0.f &&                       // (and the FOUL LINE moved)
                          !maidenNow() && aimAssistNow() == (advanced ? 1 : 2) &&   // (ROOMS AND THEIR OPTIONS)
                          strikeZoneNow() == 1 && ballGrowthNow() == 3 && (!advanced || roundsToWinNow() == 2) &&
                          shieldSizeNow() == 0 && bouncesStandard() &&   // (BOUNCES, 0.3.22)
                          feelStandard() &&                              // (THROW POWER, KNUCKLE RETURNS, 0.3.25)
                          gutterNow() == gutterStd() &&                  // (THE GUTTER, 0.3.27: 12 CM the standard)
                          returnsHomingNow() == (matchVersion >= kVerClassicBall);   // (RETURNS: HOMING, every 0.3.32 match's)
        return std_ ? 0 : 2;
    }
    // THE EFFORT CARD (0.3.30; the owner, 2026-12-12): three effort levels, each a set of the feel options (the walls,
    // the throw and the punch, aim assist, strike speed, ball growth, the strike zone, the gutter); knuckle guards,
    // shields and a timer or rounds are chosen on their own, so a level never changes them. LESSER: the rules as they
    // were to 0.3.29, standard walls; STANDARD: with LIVELY WALLS, the new standard (the owner: "let's make it the new
    // standard"; wallsLively's default); HARDER: ADVANCED's direction, first as her A of 12-12 (FIRM THROWS, MAX EFFORT
    // returns for when the guards are on, CLASSIC walls with CURVE ASSIST, FAST STRIKES, BALL GROWTH QUARTER, AIM
    // ASSIST LOW), to be confirmed after her games. Everything stays changeable after (CUSTOM SETTINGS).
    // STANDARD from 0.3.31 (the owner, 2026-12-13, after her games that day: "make STANDARD my new save 2"; she had
    // set those by hand from STANDARD and saved them): LIVELY WALLS with WALL GRIP, BANK ASSIST MEDIUM and CURVE
    // ASSIST, AIM ASSIST LOW, BALL GROWTH QUARTER, NATURAL THROWS and PUNCH RETURNS; strikes, the strike zone and the
    // gutter at regulation. The defaults below are this STANDARD's. 0.3.30's STANDARD (LIVELY WALLS alone) is custom
    // from then on (settings.cfg 13, effort.cfg 3, the relay's modes)
    // CLASSIC (EFFORT_CLASSIC 4, after CUSTOM so the numbers saved and sent before it keep their meaning; the owner,
    // 2026-12-21: "build the classic level and add the return behavior as well"): the reference game's rules as far as
    // our options have them: its throws (THROW POWER REGULATION: the straight line to 14 m/s at a 6.5 m/s hand), its
    // strikes (RETURNS ONLY: 0.5 m/s a strike on a return, nothing on a throw), its ball growth (CLASSIC), its walls
    // (CLASSIC) with its CURVE ASSIST and AIM OFF WALLS, its aim assist (as the rules say: Basic 3, Advanced 1.5
    // degrees), its gutter (the research, 2026-12-21: an 11.3 cm faceted cove along the long edges: our 12 CM) and its returns: STRAIGHT, aimed
    // as the reference aims them (Game::returnAim; returnsHoming false; every other level HOMING, as from 2026-12-17).
    // KNUCKLE RETURNS CLASSIC (0.3.33: its knuckles and shields), STRIKE ZONE CLASSIC. Its assists the reference's pro
    // ones (Brawl: aim 4.5 degrees as recorded, curve 5 degrees / 10%, knuckle 1, shield 2) with a TIMER or ROUNDS alike (the owner,
    // 2026-12-21: KNUCKLE GUARDS, SHIELDS and TIMER or ROUNDS the player's, "everything else would feel the same") (touch + 10 cm, final). With a game before 0.3.32 in the match the
    // CLASSIC BALL's options play as REGULATION and HOMING as STRAIGHT (FAIR MATCHES), so it counts as custom then
    enum { EFFORT_LESSER = 0, EFFORT_STANDARD = 1, EFFORT_HARDER = 2, EFFORT_CUSTOM = 3, EFFORT_CLASSIC = 4 };
    void setEffort(int level) {
        const bool hard = level == EFFORT_HARDER, std_ = level == EFFORT_STANDARD, cls = level == EFFORT_CLASSIC;
        wallsLively = std_; wallGrip = std_; bankAssist = std_ ? 2 : 0; aimOffWalls = cls;
        wallsClassic = hard || cls; curveAssist = hard || std_ || cls;
        throwPower = hard ? 3 : std_ ? 1 : cls ? 4 : 0; knuckleReturns = hard ? 3 : std_ ? 1 : cls ? 4 : 0;   // (CLASSIC's own, 0.3.33)
        strikeSpeed = hard ? 1 : cls ? 4 : 0; ballGrowth = cls ? 4 : hard || std_ ? 1 : 3; aimAssist = cls ? 3 : hard || std_ ? 1 : -1;   // (CLASSIC: 4.5 degrees, HIGH, 0.3.33: the reference turned 14 of the owner's 34 throws the whole 4.5, her recording of 2026-12-22)
        strikeZone = cls ? 3 : 1; gutter = 1;   // (CLASSIC's own zone, 0.3.33)
        returnsHoming = !cls;   // (RETURNS: HOMING at every other level, in every 0.3.32 match: the owner, 2026-12-17)
    }
    // ... 0.3.30's STANDARD, as chosen (settings.cfg 13 moves rules left at it to this STANDARD, once): LIVELY WALLS
    // alone. Aim assist by what it gives; knuckle returns only with the guards on
    bool standard0330() const {
        const int aim = aimAssist >= 0 ? std::min(3, aimAssist) : (advanced ? 1 : 2);
        return wallsLively && !wallGrip && bankAssist == 0 && !aimOffWalls && !wallsClassic && !curveAssist && throwPower == 0 &&
               (!knuckleGuards() || knuckleReturns == 0) && strikeSpeed == 0 && ballGrowth == 3 && aim == (advanced ? 1 : 2) &&
               strikeZone == 1 && gutter == 1;
    }
    // settings.cfg 13 (0.3.31): rules left at 0.3.30's STANDARD move to this STANDARD, once (main.cpp, after
    // loadSettings); a KNUCKLE RETURNS chosen while the guards were off is kept, as a level doesn't look at it then.
    // True when it moved them
    bool moveTo0331() {
        if (!standard0330()) return false;
        const int kr = knuckleReturns;
        setEffort(EFFORT_STANDARD);
        if (!knuckleGuards() && kr != 0) knuckleReturns = kr;
        return true;
    }
    // which level the options are set at, as chosen (the card's lit level; EFFORT_CUSTOM: none). Aim assist by what
    // it gives (-1, as the rules say, is MEDIUM in Basic); knuckle returns only with the guards on
    int effortLevel() const {
        for (int lv : {EFFORT_STANDARD, EFFORT_LESSER, EFFORT_HARDER, EFFORT_CLASSIC}) {
            Tunables r = *this;
            r.setEffort(lv);
            const auto aim = [](const Tunables& t) { return t.aimAssist >= 0 ? std::min(3, t.aimAssist) : (t.advanced ? 1 : 2); };
            if (wallsLively == r.wallsLively && wallGrip == r.wallGrip && bankAssist == r.bankAssist && aimOffWalls == r.aimOffWalls &&
                wallsClassic == r.wallsClassic && curveAssist == r.curveAssist && throwPower == r.throwPower &&
                (!knuckleGuards() || knuckleReturns == r.knuckleReturns) && (knuckleReturns == 4) == (r.knuckleReturns == 4) &&
                strikeSpeed == r.strikeSpeed &&   // (KNUCKLE RETURNS: CLASSIC counts without the guards: its shields)
                ballGrowth == r.ballGrowth && aim(*this) == aim(r) && strikeZone == r.strikeZone && gutter == r.gutter &&
                returnsHoming == r.returnsHoming)
                return lv;
        }
        return EFFORT_CUSTOM;
    }
    // ... as it plays (each option through FAIR MATCHES' *Now, in this room and with these players): what the
    // statistics count. An option an older player's game can't play leaves HARDER the level the host chose (with a
    // 0.3.26 player: FULL EFFORT for FIRM and MAX EFFORT, no CLASSIC); STANDARD only with every game 0.3.27 or later
    // (below); anything else changed, custom. In a room without the walls'
    // options (FIREBALL BLITZ) LESSER and STANDARD are the same, and STANDARD is asked first
    int effortNow() const {
        for (int lv : {EFFORT_STANDARD, EFFORT_LESSER, EFFORT_HARDER, EFFORT_CLASSIC}) {
            // (its throws, knuckles, shields and strike zone need every game 0.3.33: with a 0.3.32 one they play as
            // REGULATION, so the match isn't CLASSIC's to count; the 0.3.33 review, 2026-12-26)
            if (lv == EFFORT_CLASSIC && matchVersion < kVerClassicDeflect) continue;
            // (STANDARD from 0.3.31 plays whole only with every game in the match 0.3.27 or later, CURVE ASSIST's: with an
            // older one it counts as what plays, LESSER's rules (a 0.3.20 player: no room options) or custom, so STANDARD's
            // statistics are its own. 0.3.30's STANDARD differed from LESSER in its walls alone, so it could stay the host's
            // level; HARDER still does: the code review, 2026-12-13)
            if (lv == EFFORT_STANDARD && matchVersion < kVerClassic) continue;
            Tunables r = *this;
            r.setEffort(lv);
            if (wallsLivelyNow() == r.wallsLivelyNow() && wallGripNow() == r.wallGripNow() && bankAssistNow() == r.bankAssistNow() &&
                wallsClassicNow() == r.wallsClassicNow() && curveAssistNow() == r.curveAssistNow() &&
                aimOffWallsNow() == r.aimOffWallsNow() && naturalThrowNow() == r.naturalThrowNow() &&
                fullThrowNow() == r.fullThrowNow() && firmThrowNow() == r.firmThrowNow() &&
                (!knuckleGuards() || (punchReturnsNow() == r.punchReturnsNow() && fullPunchNow() == r.fullPunchNow() &&
                                      maxPunchNow() == r.maxPunchNow())) &&
                classicDeflectNow() == r.classicDeflectNow() && classicThrowNow() == r.classicThrowNow() &&
                perStrike() == r.perStrike() && returnPerStrike() == r.returnPerStrike() && aimAssistNow() == r.aimAssistNow() && strikeZoneNow() == r.strikeZoneNow() &&
                ballGrowthNow() == r.ballGrowthNow() && gutterNow() == r.gutterNow() && returnsHomingNow() == r.returnsHomingNow())
                return lv;
        }
        return EFFORT_CUSTOM;
    }

    // ---- arena / layout
    Vec3 start[kMaxPlayers] = {{-7.0f, 0, 0}, {7.0f, 0, 0},        // Start_Player0/1 (UE x = -700/+700 cm);
                               {0, 0, -7.0f}, {0, 0, 7.0f}};      // 2, 3: FOUR CORNERS' other two corners
    Vec3 spawner[kMaxPlayers] = {{-6.48f, 0, 0}, {6.48f, 0.02f, 0},  // ProjectileSpawner_Locator_Player0/1
                                 {0, 0, -6.48f}, {0, 0, 6.48f}};
    // FOUR CORNERS (0.3.12): four players (2 otherwise), their teams, and 3 v 1's lone player: their hits count
    // onePoints and their shield never breaks
    int players = 2;
    int teamMode = TEAMS_FFA;
    int theOne = 0;
    bool oneTurns = false;   // 3 v 1 online: THE ONE takes turns each match (true) or is the host (owner 2026-10-30); practice: you
    int onePoints = 2;
    // FIREBALL BLITZ (owner, 2026-10-30): every throw a fireball, hopping along the floor (fireGravity down; each floor bounce
    // back up to fireHop, its speed along the floor kept, at least fireMinSpeed); it fizzles out at its fireBounces-th
    // bounce (floor, walls, ceiling) or after fireLife s. A hit takes 1 of your `health` (1, 3, 5 or 10); at 0 you are out,
    // and ringWarn s later the room closes in on those left; the last one standing wins (at time: the most health,
    // then sudden death at 1 each). fireBalls: how many of your fireballs can be in the room at once (1, 2, 3; 4 =
    // RAPID FIRE: 3, and the tee refills at once). octPlayers: practice, how many play (2 to 4: you and bots)
    int health = 5, fireBalls = 3, octPlayers = 4;   // (BALLS: THREE by default: owner, 2026-11-02)
    // FIREBALL BLITZ in teams (0.3.24; the owner, 2026-11-20: "I wanted to select 3 against 1 where I was the 1"): the
    // room's TEAMS, as FOUR CORNERS has them (the same setting). A teammate's fireball passes through you as your own
    // does (no friendly fire), 3 v 1's THE ONE starts with three times the HEALTH, and a team wins when the other team
    // is all out (at time: the most health left between them). FAIR MATCHES: with a player before 0.3.24 in it, the room
    // is everyone for themselves. A guest learns it from the host's snapshot (blitzTeams; an older host sends none)
    static constexpr int kVerBlitzTeams = 3024;
    bool blitzTeams = true;
    bool blitzTeamsNow() const { return blitzTeams && matchVersion >= kVerBlitzTeams; }
    float fireGravity = 12.f, fireHop = 1.0f, fireMinSpeed = 5.f, fireLife = 5.f, ringWarn = 2.f;   // (hop: to the waist)
    int fireBounces = 4, rapidLimit = 3;
    // (only hits from the hips up count: owner, 2026-11-02, "I don't want feet getting hit to count", "include the butt":
    // FIREBALL BLITZ's body goes on below the torso, round the hips and seat, as far as hipBottom below the head)
    float hipBottom = 1.0f, hipRadius = 0.17f;
    float fireGuardPad = 0.05f;  // ... and a knuckle guard or shield meets a fireball this much sooner (they come in low)
    float foulLineX = 4.73f;                                  // FoulLine_Player0/1 at x = -/+473 cm
    // a ball outside this box has left the arena (respawns): below outLow, above outHigh, |x| > outX, |z| > outZ
    float outLow = -1.f, outHigh = 6.f, outX = 11.f, outZ = 4.f;
    float spawnerIdleHeight = 1.15f;                          // BrawlProjectIleSpawnerBP.IdleTransform z=115 cm
    float springK = 25.0f, springDamping = 16.0f;             // DampedSpring SpringConstant / DampingConstant
    float respawnDelay = 0.1f, postSpawnDelay = 0.1f;         // BrawlProjectIleSpawnerBP RespawnDelay/PostSpawnDelay

    // ---- throw
    float throwMinHandSpeed = 0.50f;          // ThrowHandler.MinSpeedThreshold = 50 cm/s
    float throwVelocityWindow = 0.15f;        // ThrowHandler.AverageVelocityWindowSizeSeconds
    // HANDS (the competition build, the owner's test 2026-11-15; on dev 0.3.27 for the Spatial edition's BARE HANDS, the
    // owner: "bring them in for hands players only"): for a player on hands (PlayerState::onHands) a ball they just
    // threw can't be caught again this soon, by either hand (on hands a closed hand caught it straight back: the other
    // hand clenched as you threw, or the throwing hand's fingers still closed after the release). Controllers: as ever
    float recatchDelay = 0.4f;
    // HANDS: a player on hands reaches this much further for their ball (the grab off the spawner and the catch; the
    // plan, docs/PLAN_HANDS.md: the cameras' depth is less exact than a controller's; owner and a player, 2026-11-15:
    // a ball coming back is hard to catch unless the fist is already made)
    float handsReach = 1.25f;
    // HANDS, RELEASE: SWING (0.3.29, its player's own choice; FINGERS, the standard, as ever): a bare hand let go as its
    // swing peaks has its throw measured over this, not throwVelocityWindow: the hand's speed as it lets go, as a
    // controller's trigger gives it at the swing's fastest (MOJO's throw log, 2026-12-05: a controller's measure 90% of
    // the swing's fastest; over 0.15 s a bare hand let go that early would read its swing's slow start)
    float swingThrowWindow = 0.08f;
    // Launch speed
    //   t = clamp((hand - minInputSpeed) / (maxInputSpeed - minInputSpeed), 0, 1)
    //   speed = lerp(minProjectileThrownSpeed, maxProjectileThrownSpeed + strikes * SpeedIncreasePerStrike, t)
    float minInputSpeed = 0.0f, maxInputSpeed = 6.50f;        // Brawl tuning 0 / 650 cm/s (C++ defaults 150 / 800)
    float projectileMinSpeed = 0.0f, projectileMaxSpeed = 14.0f;
    float speedIncreasePerStrike = 0.5f;      // UProjectileSpeedParams.SpeedIncreasePerStrike 50 cm/s
    // STRIKE SPEED (0.3.19, a host's MATCH OPTION; owner 2026-11-11: regulation stays the default): 0 REGULATION (the
    // original's 0.5 m/s a strike), 1 FAST (1.0), 2 FASTER (1.5). Two-player rooms (classic, DIAMOND) only
    int strikeSpeed = 0;
    // FAIR MATCHES (owner, 2026-11-15: "if your opponent is playing with a smaller foul line than you can have or see
    // then we have broken a fairness rule"): a rule-changing option plays only when every player's game has it. Each
    // records the first version with it (0.3.20 = 3020); the host sets matchVersion to the oldest game among the
    // match's players (games before 0.3.20 don't say theirs: 0) and an option newer than that plays at regulation for
    // the match. The host's choice is kept for the next match. A new option that changes play gets its version here
    // and goes through *Now() (docs/BUILD_REVIEW_CHECKLIST.md)
    // (0.3.20 is also the Meta competition build, frozen on 11-15 with the FOUL LINE but without THE REACH ROUND THE
    // FIST, KNUCKLES ON THE FIST and ROOMS AND THEIR OPTIONS: those are 0.3.21, so a judge's game plays them as before)
    static constexpr int kVerStrikeSpeed = 3019, kVerFoulLine = 3020, kVerReach = 3021, kVerKnuckle = 3021, kVerAll = 1 << 30;
    // BARE HANDS (0.3.29): the hands rules (recatchDelay, handsReach, PlayerState::onHands) for a player on bare hands
    static constexpr int kVerHands = 3029;
    bool handsRulesNow() const { return matchVersion >= kVerHands; }
    int matchVersion = kVerAll;   // (offline, and every guest: all; guests get the host's rules as they play)
    // (3 RETURNS ONLY, 0.3.32: with an older game in the match, REGULATION)
    int strikeSpeedNow() const {
        if (matchVersion < kVerStrikeSpeed) return 0;
        if (strikeSpeed >= 4) return matchVersion >= kVerClassicDeflect ? 4 : 0;   // (4 THROWS AND RETURNS, 0.3.33)
        if (strikeSpeed >= 3) return matchVersion >= kVerClassicBall ? 3 : 0;
        return std::max(0, strikeSpeed);
    }
    int foulShiftNow() const { return matchVersion >= kVerFoulLine ? std::max(-2, std::min(2, foulShift)) : 0; }
    bool fistReachNow() const { return matchVersion >= kVerReach; }   // (THE REACH ROUND THE FIST, below)
    // FOUL LINE (0.3.20, a host's MATCH OPTION; owner 2026-11-15): the line moved in steps of 0.5 m, +1 / +2 LONGER (toward
    // the centre: a longer way to throw to clear it), -1 / -2 SHORTER; the foul zone moves with it. The classic room only
    // (Basic, Advanced): not the four-player rooms, nor DIAMOND (its foul zone is the platform)
    int foulShift = 0;
    float foulMove() const { return experimental ? 0.f : 0.5f * foulShiftNow(); }
    float perStrike() const {   // (a throw's, and a deflection's cap)
        const bool twoPlayer = !experimental || expRoom == ROOM_DIAMOND;
        if (twoPlayer && strikeSpeedNow() == 3) return 0.f;   // (RETURNS ONLY: nothing on a throw)
        if (twoPlayer && strikeSpeedNow() == 4) return speedIncreasePerStrike;   // (THROWS AND RETURNS: regulation's on a throw)
        return speedIncreasePerStrike * (1 + (twoPlayer ? strikeSpeedNow() : 0));
    }
    // ... and a return's to its owner, for each of the owner's strikes (RETURNS ONLY's alone; otherwise none, as ever)
    float returnPerStrike() const {
        const bool twoPlayer = !experimental || expRoom == ROOM_DIAMOND;
        return twoPlayer && strikeSpeedNow() >= 3 ? speedIncreasePerStrike : 0.f;
    }
    // ROOMS AND THEIR OPTIONS (0.3.21; the owner's design, 2026-11-17, and players' reports that day: the ball grows
    // too big too fast, maybe more aim assist): more of the host's options for a room, in the two-player rooms (the
    // SQUARE, DIAMOND) for now; each through FAIR MATCHES (an older player in the match: as the rules say). DIAMOND
    // plays either match too (the owner, 11-17: the SQUARE's options): a timed match or rounds, as any version can
    // SHIELDS: ALWAYS ON (MAIDEN, the community's name; the owner: it never breaks): with shields on, your shield is up
    // whenever you hold your ball, charged or not, and a block never breaks it
    bool maiden = false;
    // AIM ASSIST (the owner: four steps): -1 as the rules say (Basic MEDIUM, Advanced LOW), 0 OFF, 1 LOW
    // (aimCorrectAdvancedDeg, 1.5 deg), 2 MEDIUM (aimCorrectBasicDeg, 3), 3 HIGH (half as much again, 4.5)
    int aimAssist = 1;   // (LOW: the STANDARD from 0.3.31; to 0.3.30 -1)
    // STRIKE ZONE: 0 SMALL (a ring of 50 cm radius), 1 REGULATION (strikeZoneRadius, 70 cm), 2 LARGE (90 cm), 3 CLASSIC
    // (0.3.33, the owner, 2026-12-21: CLASSIC with "the same values they remember": REGULATION's 70 cm counted as the
    // reference counts it, the ball touching it, without our 10 cm beyond; REGULATION with a game before 0.3.33 in the match)
    int strikeZone = 1;
    // BALL GROWTH with strikes (the owner: none, quarter, half, regulation): that share of the regulation growth
    int ballGrowth = 1;   // (QUARTER: the STANDARD from 0.3.31; to 0.3.30 regulation, 3)
    static constexpr int kVerRoomOptions = 3021;
    bool roomOptionsNow() const { return matchVersion >= kVerRoomOptions && (!experimental || expRoom == ROOM_DIAMOND); }
    bool maidenNow() const { return shields && maiden && roomOptionsNow(); }
    int aimAssistNow() const { return roomOptionsNow() && aimAssist >= 0 ? std::min(3, aimAssist) : (advanced ? 1 : 2); }
    int strikeZoneNow() const {
        if (!roomOptionsNow()) return 1;
        if (strikeZone >= 3) return matchVersion >= kVerClassicDeflect ? 3 : 1;
        return std::max(0, strikeZone);
    }
    float strikeGraceNow() const { return strikeZoneNow() == 3 ? 0.f : strikeGrace; }   // (CLASSIC: touching, no more)
    int ballGrowthNow() const {   // (4 CLASSIC, 0.3.32: with an older game in the match, REGULATION, as theirs reads it)
        if (!roomOptionsNow()) return 3;
        if (ballGrowth >= 4) return matchVersion >= kVerClassicBall ? 4 : 3;
        return std::max(0, ballGrowth);
    }
    // THE CLASSIC BALL (0.3.32; the owner, 2026-12-15, from her research on the reference game: three ways its ball
    // differs from ours, each a host's option so a room can play as the reference does; the defaults and the standard
    // unchanged, the "classic" choices for a preset later). Each through FAIR MATCHES: with an older game in the match,
    // the choice plays as REGULATION (BALL GROWTH, STRIKES) or STRAIGHT (RETURNS).
    // BALL GROWTH: CLASSIC (ballGrowth 4): the reference's size, cbrt(1 + 0.25 x strikes) (its volume grows by a
    //   quarter a strike: 1.26x at 4, 2.26x at 42), within maxBallScaleNow() all the same.
    // STRIKES: RETURNS ONLY (strikeSpeed 3): a throw gets nothing for strikes; a return to its owner (off the
    //   opponent's back wall, or blocked into the blocker's own zone) flies at returnSpeed + 0.5 m/s for each of the
    //   owner's strikes (returnPerStrike).
    // STRIKES: THROWS AND RETURNS (strikeSpeed 4, 0.3.33, THE EFFORT CARD's CLASSIC): both: a throw's top speed 0.5 m/s
    //   more a strike (regulation's), and RETURNS ONLY's on a return. The original's, measured: her recorded throws
    //   there rose with her strikes as (14 + 0.5 N) / 6.5 of her hand's speed (THROW POWER: CLASSIC, above); the
    //   researcher's reading (re/knuckle/Researcher_Answers.md 5: throws never read it) didn't match the recording.
    //   With an older game in the match: REGULATION
    // RETURNS: HOMING (returnsHoming): a return turns toward the owner's chest at up to homingTurnRate degrees a second
    //   all the way, its speed kept. Not a fouled or short ball's way home (homing, the magnetic pull to the spawner):
    //   those as ever. From 2026-12-17 the rule in every 0.3.32 match (the owner: "i think it needs to be always on"),
    //   every level, every room, practice and the lessons too: the bots read it (predictBall homes on where their chest
    //   will be). With an older game in the match, STRAIGHT (aimed at the owner once, no seeking), as theirs plays it.
    //   returnsHoming false (STRAIGHT) only where it is still chosen, or a guest of an older host
    static constexpr int kVerClassicBall = 3032;
    //   AIMED, NOT SEEKING (the owner, 2026-12-19: "it homes in on your head for the direction and then just goes
    //   straight in that direction"): HOMING takes its aim at the owner's head as the return starts, then flies straight;
    //   STRAIGHT aims at the chest. The seeking all the way (homingSeeks, homingTurnRate) is kept, off, for a training
    //   room or another use later (her words: "a bonus training room or something else down the road"); never on in a
    //   match, nor sent: every 0.3.32 game plays the aim alone
    bool returnsHoming = true;
    bool homingSeeks = false;
    float homingTurnRate = 90.f;
    bool returnsHomingNow() const { return returnsHoming && matchVersion >= kVerClassicBall; }
    // STRAIGHT in a match of 0.3.32 games (only THE EFFORT CARD's CLASSIC sets it, 2026-12-21): the reference's own aim
    // (Game::returnAim): older games' STRAIGHT aims at the chest, as theirs does
    bool returnsClassicNow() const { return !returnsHoming && matchVersion >= kVerClassicBall; }
    bool returnsSeekNow() const { return homingSeeks && returnsHomingNow(); }   // (the ball turning toward the head all the way)
    float aimAssistDeg() const {   // how far a throw may be turned toward its target
        const int s = aimAssistNow();
        return s == 0 ? 0.f : s == 1 ? aimCorrectAdvancedDeg : s == 2 ? aimCorrectBasicDeg : 1.5f * aimCorrectBasicDeg;
    }
    float strikeRadius() const {   // (CLASSIC: REGULATION's size)
        const int z = strikeZoneNow() == 3 ? 1 : strikeZoneNow();
        return strikeZoneRadius + 0.2f * (float)(z - 1);
    }
    float growthShare() const { static const float k[5] = {0.f, 0.25f, 0.5f, 1.f, 1.f}; return k[ballGrowthNow()]; }   // (CLASSIC: its own, Game::strikeScale)
    // ROUNDS (the owner, 2026-11-17: how many rounds; timed rounds too, advancedRoundTime): a match of rounds is BEST
    // OF 1, 3, 5, 7 or 9 (advancedRoundsToWin 1 to 5 rounds won; regulation BEST OF 3; the owner: a most we allow)
    int roundsToWinNow() const { return roomOptionsNow() ? std::max(1, std::min(5, advancedRoundsToWin)) : 2; }
    // SHIELD SIZE (the owner, 2026-11-17: the shield felt small in the hand): 0 REGULATION, 1 +25%, 2 +50%, 3 +75%,
    // 4 DOUBLE, its width and height (the plate drawn with it; SHIELDS: OFF is the way to none)
    int shieldSize = 0;
    int shieldSizeNow() const { return roomOptionsNow() ? std::max(0, std::min(4, shieldSize)) : 0; }
    // BOUNCES (0.3.22; the ideas of ProjectArena-public pull request #26, as the host's options: the owner, 2026-11-18):
    // how the ball comes off the court, in the two-player rooms (the SQUARE, DIAMOND), each through FAIR MATCHES.
    // WALLS: LIVELY: a side wall cuts only the ball's speed into it, to sideWallElasticity (STANDARD: the whole speed to
    //   elasticity, 90%). WALL GRIP: the floor, ceiling and side walls grip the ball as a solid sphere (friction
    //   bankFriction) and the knuckle guards where they meet it (knuckleFriction): a bounce trades its sideways motion and
    //   spin, and the spin curves it after. BANK ASSIST (OFF, LOW, MEDIUM, HIGH): after a bounce, a leg about to just miss
    //   the opponent is turned toward them, bankAssistDeg() at most, bankTurnRate degrees a second, once (the players' own
    //   throws; AIM ASSIST still turns the throw itself)
    // (LIVELY WALLS the standard from 0.3.30, THE EFFORT CARD's STANDARD: the owner, 2026-12-12; the standard walls
    // are LESSER's)
    // (WALL GRIP and BANK ASSIST MEDIUM the STANDARD from 0.3.31: the owner, 2026-12-13)
    bool wallsLively = true, wallGrip = true;
    int bankAssist = 2;
    static constexpr int kVerBounces = 3022;
    // THE BALL IN THE LEFT PALM (a player's report, 2026-11-19: in the right hand the ball sits "in my palm" under the shield, in
    // the left "more like" a ring): holdOffset is the right hand's point, 8 cm out of the palm along grip -X; the left
    // palm faces +X, so the left hand held it 8 cm off the back of the hand (the TUNING tool drew it mirrored, the game
    // didn't). Mirrored for the left hand: where a held ball sits and where its throw starts, so it plays when everyone's
    // game has it (FAIR MATCHES); a guest plays it as its host says (palmHold, in the snapshots; older hosts: not)
    static constexpr int kVerPalm = 3022;
    bool palmHold = true;
    bool palmHoldNow() const { return palmHold && matchVersion >= kVerPalm; }
    // BOUNCES IN FOUR CORNERS (0.3.26; the owner, 2026-11-22: "Why not four corner, did we include bounciness and wall
    // options in them?"): FOUR CORNERS' own walls (between the corners; near a player's corner they are its back wall)
    // and BANK ASSIST toward whichever of its rivals a bank's last leg passes nearest, with two players or four
    static constexpr int kVerCornerBounces = 3026;
    bool cornersBounceRoom() const { return experimental && expRoom == ROOM_CORNERS; }
    bool bouncesNow() const {
        return (roomOptionsNow() && matchVersion >= kVerBounces) || (cornersBounceRoom() && matchVersion >= kVerCornerBounces);
    }
    bool wallsLivelyNow() const { return bouncesNow() && wallsLively && !wallsClassicNow(); }
    bool wallGripNow() const { return bouncesNow() && wallGrip && !wallsClassicNow(); }   // (CLASSIC, 0.3.27: neither with it)
    int bankAssistNow() const { return bouncesNow() ? std::max(0, std::min(3, bankAssist)) : 0; }
    float bankAssistDeg() const { static const float k[4] = {0.f, 0.8f, 1.6f, 2.4f}; return k[bankAssistNow()]; }
    bool bouncesStandard() const { return !wallsLivelyNow() && !wallGripNow() && bankAssistNow() == 0 && !wallsClassicNow() && !curveAssistNow() &&
                                         !aimOffWallsNow(); }
    // THROW AND PUNCH FEEL (0.3.25; a player's report, 2026-11-22: a light throw "without any effort" comes out much
    // faster than it should, and a knuckle return depends more on how fast the ball came in than on the punch; the
    // owner: two more of the host's options, on BOUNCES' page; the SQUARE, DIAMOND and FOUR CORNERS (the owner, the same
    // day: "Why not four corner"); not FIREBALL BLITZ, whose throws are fireballs), each through FAIR MATCHES.
    // THROW POWER: 0 REGULATION (the ball 2.15 times the hand's speed: maxInputSpeed to projectileMaxSpeed, straight),
    //   1 NATURAL (on a curve, (hand / maxInputSpeed) ^ throwCurve of the full speed: a light throw slow, a full throw
    //   as fast as ever). People's throws only: a bot's arm is its level, so the bots throw as they always have.
    //   4 CLASSIC (0.3.33; the owner, 2026-12-22, after playing the original: "like throwing in molasses"): REGULATION's
    //   straight line, the hand's speed taken at the controller (its grip pose), not at the launcher point 25 cm ahead
    //   of it, as the original measured it: her 2026-12-13 recording in the original (ReGenerator scratch\vr1.jsonl,
    //   25 throws) has every ball at the controller's own 0.15 s average x (14 + 0.5 a strike) / 6.5 (2.15 at no
    //   strikes, 9 throws, within 6%), the launcher point's at about half that. A wrist snap swings the point ahead
    //   twice as fast as the hand: her CLASSIC throws, 2026-12-21, read 6.3 m/s there for 3.4 at the hand. A throw at or
    //   under classicTossSpeed (2.8 m/s) is a slow toss: juggling, home on its spawner's spring, as the original's
    // KNUCKLE RETURNS: 0 REGULATION (the ball bounces off the moving fist: deflectRestitution of its speed into the guard
    //   back, the fist's speed along the guard's face added), 1 PUNCH (punchRestitution of it back, and the fist's speed
    //   punchGain more on top: a still fist drops it back softly, a real punch sends it hard whatever came in)
    int throwPower = 1, knuckleReturns = 1;   // (NATURAL and PUNCH the STANDARD from 0.3.31: the owner, 2026-12-13)
    static constexpr int kVerFeel = 3025;
    // (a ball coming in at 10 m/s: a still fist sends it back at 4.5 (REGULATION 9), a 3 m/s punch at about 12 (14, the
    // most); at 5 m/s: 2.3 still (4.5), 9.6 punched (10.2). A hand at 2 m/s throws 2.1 m/s NATURAL (4.3), at 5 m/s 9.2 (10.8))
    float throwCurve = 1.6f, punchRestitution = 0.45f, punchGain = 1.0f;
    bool feelRoom() const { return !experimental || expRoom == ROOM_DIAMOND || expRoom == ROOM_CORNERS; }
    bool feelNow() const { return feelRoom() && matchVersion >= kVerFeel; }
    // FULL EFFORT (0.3.26; the same player, after trying 0.3.25's: "a noticeable improvement ... it still feels a little
    // too easy"; "at least 50% more effort to mimic" the original; the owner: "I will add the stronger levels for each"):
    // 2 for either. THROW POWER: FULL EFFORT, NATURAL's curve with top speed only at fullEffort times the hand speed
    // (9.75 m/s, not 6.5). KNUCKLE RETURNS: FULL EFFORT, PUNCH's numbers over fullEffort (30% of the incoming speed
    // back, the fist's 0.67 on top): the same return takes half as much punch again. With a 0.3.25 player in the match
    // they play as NATURAL and PUNCH (theirs); older, REGULATION
    static constexpr int kVerFullEffort = 3026;
    float fullEffort = 1.5f;
    bool naturalThrowNow() const { return feelNow() && throwPower >= 1 && throwPower <= 3; }   // (4: CLASSIC, below)
    bool classicThrowNow() const { return feelNow() && throwPower == 4 && matchVersion >= kVerClassicDeflect; }
    // THE CLASSIC THROW's hand (0.3.33; the owner, 2026-12-22: "a 1 to 1 experience with classic"), with THROW POWER:
    // CLASSIC, on controllers: (1) the ball is held while the trigger is fully pulled and let go as it leaves that, as
    // the original's lancer (her 12-13 recording: its InLancerActive went 0 in the very packet of each of 25 launches,
    // the trigger then 0.75 at most, a frame before 0.8 to 1.0): the trigger read through classicTrigger, so under
    // classicFullPull it is under the release's 0.35 and a pickup or catch (0.5, 0.55) takes about 0.85; (2) a held
    // ball sits at the launcher, 25 cm in front of the controller, where the original holds and launches it
    // (holdLocal), not in the fist (the owner's TUNING, 10-19, kept for every other level)
    // (0.9: the ReGenerator's reading of the lancer's own state, 2026-12-22: never active under 0.8995 in 4018 packets)
    float classicFullPull = 0.9f;
    // ... and its spin (the researcher, 2026-12-22, Researcher_Answers.md 11): only how far the hand turns round the
    // release, from classicSpinHalf before it to classicSpinHalf after: q_end x inverse(q_start), the shorter way, its
    // angle over the 43.3 ms its rate (capped at maxSpin, 30), its axis the turn's. So the ball leaves classicSpinHalf
    // after the trigger does, its speed measured then (her recording: the ball left about 40 ms after the hand's peak).
    // Every release launches, however slow (the recording has 0.2 and 0.5 m/s launches): a slow one is the toss
    float classicSpinHalf = 0.0217f;
    // ... and a SLAP SHOT (my ball caught and sent back in one swing; the owner, 2026-12-25): its speed counts the hand's
    // motion since the catch only, as the original empties its record there (Researcher_Answers.md 18; 14 slaps of the
    // owner's own in the original, 2026-12-24). Counted from before it, the hand still reaching back made slaps weak.
    // Over classicSlapMin at least: two or three samples
    float classicSlapMin = 0.03f;
    float classicTrigger(float t) const {
        return t <= classicFullPull ? t * (0.35f / classicFullPull) : 0.35f + (t - classicFullPull) * (0.65f / (1.f - classicFullPull));
    }
    // THE CLASSIC BALL's life (0.3.33): with CLASSIC returns, none of the port's own helpers, as the original: no short
    // throw sent home (recallSpeed / recallTime), no stuck ball sent home (stuckDistance / stuckTime: its 16 bounces
    // end a ball), no second reach round the fist; its slow toss (THROW POWER: CLASSIC) and its fouls as ever
    bool classicPlayNow() const { return returnsClassicNow() && matchVersion >= kVerClassicDeflect; }
    bool punchReturnsNow() const { return feelNow() && knuckleReturns >= 1 && knuckleReturns <= 3; }   // (4: CLASSIC, below)
    bool fullThrowNow() const { return naturalThrowNow() && throwPower >= 2 && matchVersion >= kVerFullEffort; }
    bool fullPunchNow() const { return punchReturnsNow() && knuckleReturns >= 2 && matchVersion >= kVerFullEffort; }
    // FULL EFFORT'S STEPS (0.3.27; the same player, after trying 0.3.26's: "the full effort throw went a little too far
    // and needs to be scaled back a bit. The knuckle returns could still use a touch more 'effort'"; the owner: options
    // to dial in, the defaults as they are): 3 for either, beside FULL EFFORT. THROW POWER: FIRM, NATURAL's curve with
    // top speed at firmThrowEffort times the hand speed (less than FULL EFFORT's). KNUCKLE RETURNS: MAX EFFORT, PUNCH's
    // numbers over maxPunchEffort (more than FULL EFFORT's: 26% of the incoming speed back, the fist's 0.59 on top).
    // With a 0.3.26 player in the match they play as FULL EFFORT
    static constexpr int kVerEffortSteps = 3027;
    float firmThrowEffort = 1.3f, maxPunchEffort = 1.7f;
    bool firmThrowNow() const { return fullThrowNow() && throwPower == 3 && matchVersion >= kVerEffortSteps; }
    bool maxPunchNow() const { return fullPunchNow() && knuckleReturns == 3 && matchVersion >= kVerEffortSteps; }
    float throwEffortNow() const { return firmThrowNow() ? firmThrowEffort : fullEffort; }
    float punchEffortNow() const { return maxPunchNow() ? maxPunchEffort : fullEffort; }
    // KNUCKLE RETURNS: CLASSIC (0.3.33; the owner, 2026-12-21: "yes, build CLASSIC KNUCKLES & SHIELDS"): 4, knuckles and
    // shields as the reference's (re/knuckle, the research of 2026-12-21): the ball off the guard (the plane the player
    // faces) or the shield (its face), its speed against the hand's; then toward where the hand moves, wholly from
    // classicFullHand m/s, and up to classicDeflectAdd m/s faster with it (a shield moving away: a plain bounce); the
    // cap projectileMaxSpeed + classicCapExtra + 0.5 a strike; aim assist classicKnuckleAssistDeg (an opponent's ball)
    // and classicShieldAssistDeg; a shield's glance spins it (classicFriction, to classicMaxSpin) and curves it as CURVE
    // ASSIST does; the ball blocks nothing for classicQuiet s after. Your own ball off your guard: JUGGLING, the ball
    // small (juggleRadius), no longer at one speed, pulled to your spawner on a damped spring (juggleSpring,
    // juggleDamp, juggleSquare; per metre), its spin fading at juggleSpinFade a second; held there, it is yours to take
    // as ever. With a game before 0.3.33 in the match: REGULATION (FAIR MATCHES)
    static constexpr int kVerClassicDeflect = 3033;
    float classicFullHand = 8.f, classicDeflectAdd = 5.f, classicCapExtra = 5.f, classicKnuckleAssistDeg = 1.f;
    int classicMaxStrikes = 42;   // (BALL GROWTH: CLASSIC grows to the reference's last strike, MaxStrikes 42, and no further)
    float classicShieldAssistDeg = 2.f, classicFriction = 25.f, classicMaxSpin = 30.f, classicQuiet = 0.2f, classicTossSpeed = 2.8f;
    float juggleRadius = 0.056f, juggleSpring = 25.f, juggleDamp = 16.f, juggleSquare = 10.f, juggleSpinFade = 0.2f;
    bool classicDeflectNow() const { return feelNow() && knuckleReturns == 4 && matchVersion >= kVerClassicDeflect; }
    // THE PICKUP (0.3.29; the owner, 2026-12-07, on MOJO: "the ball is getting picked up by the tractor beam too far
    // from the ball"; the trigger held, walking up to it, it came 49 to 53 cm off the spawner into her palm). Until
    // 0.3.28 a ball came off the spawner within the catch's reach (catchHalfHeight and the ball's radius round the
    // catcher, 22 cm in front of the hand, and round the fist) or, a trigger press, within 25 cm of the launcher, 25 cm
    // in front; and a held ball sits in the palm since 10-19 (holdOffset; before, 15 to 25 cm out in front), so it
    // could jump about 55 cm. (The original's catcher reaches as far straight ahead, 57 cm, and less to the sides: a
    // capsule 12.5 cm round and 50 cm long, along the line the hand points.) Now it comes off only within pickupClose
    // and the ball's radius of where it will sit in the palm: 20 cm for a standard ball, the hands rules handsReach
    // times that (25 cm), a press or the trigger held. She tried 25 cm on MOJO as a host option, BALL PICKUP: CLOSE
    // (557e11a): "close is better, don't make that a choice just make it default", "it could be a little closer but
    // not much more". A ball caught in flight is caught as ever ("so we can slap shot"); people's pickups only (a bot
    // reaches for its ball as it always has). FAIR MATCHES: with an older version in the match, the old way. A guest
    // has it from the host's feel byte (pickupOldWay); FIREBALL BLITZ sends none, so there a guest looks ahead the new
    // way, and an older host's grab only shows a moment later
    static constexpr int kVerPickup = 3029;
    float pickupClose = 0.10f;
    bool pickupOldWay = false;   // (a guest: its host takes balls off the spawner the old way)
    bool pickupCloseNow() const { return matchVersion >= kVerPickup && !pickupOldWay; }
    // THE GUTTER (0.3.27; a player's note, the owner, 2026-11-24: "off in the areas we have sharp edges is just not how it
    // should be ... the highlighted area is a gutter, this has function in the game and makes some wild angles and
    // throws"): a curved cove along the room's long edges, where the floor and the ceiling meet the side walls (the
    // SQUARE; DIAMOND: its four long corners), 7 flat facets 11.25 degrees apart (gutterStrips), so a ball that reaches
    // it leaves at an angle by where on it it lands. A host's option: 0 OFF, 1 12 CM, 2 25 CM, 3 40 CM (its radius);
    // 12 CM the standard (the owner, 2026-11-25: "the 12 cm gutter should be on by default as standard across all the
    // rooms"): on by default, a match with it a standard one in the stats, OFF or another size custom. FOUR CORNERS
    // (two players or four) too: along its side walls, not the back walls in the players' corners (the reference
    // court's end walls are square). A gutter hit plays as the wall it joins (WALLS: LIVELY, WALL GRIP), in
    // a player's own end past the foul line as their foul zone (the zone's own facets, 5 cm inside, as its floor's
    // slab), and never as floor for a ball blocked into your end. With a 0.3.26 player in the match: none
    static constexpr int kVerGutter = 3027;
    int gutter = 1;
    bool gutterRoom() const { return (roomOptionsNow() || cornersBounceRoom()) && matchVersion >= kVerGutter; }
    int gutterNow() const { return gutterRoom() ? std::max(0, std::min(3, gutter)) : 0; }
    int gutterStd() const { return gutterRoom() ? 1 : 0; }   // (the standard: 12 CM where the room and every player has it)
    // CLASSIC BOUNCES and CURVE ASSIST (0.3.27; the owner, 2026-11-25: "build classic bounces and curve correction"; the
    // research session's code pass of the reference game, 2026-11-24, the developers' research notes). Both options in
    // the rooms with BOUNCES, off by default (the owner's rule for feel changes); a 0.3.26 player in the match: neither.
    // WALLS: CLASSIC, the reference's flight and bounces: every surface cuts only the speed into it, to elasticity (0.9),
    // the speed along it kept, and that is the ball's new speed; then its spin pushes it sideways, classicSpinBounce
    // (0.1 m/s) for each rad/s across the surface, which turns it without changing its speed (the CLASSIC level, 0.3.33:
    // and changes its speed, as the reference's recorded bounces do); the spin kept. In flight
    // its curve is classicMagnus x |v| x (spin x v) x (1 - |axis . v^|) (the reference's 1.5e-5 in cm: about ours at
    // 10 m/s, twice at 20), the spin never fading. LIVELY and WALL GRIP don't play with it.
    // CURVE ASSIST: at a person's throw with spin, its axis turned about the throw by up to curveAssistDeg and its rate
    // scaled by up to curveAssistPct (Basic 30 degrees and 35%, Advanced 5 and 10%: the reference's beginner and pro),
    // keeping the variant whose flight passes nearest the target (Game::curveAssistSpin); before AIM ASSIST, as there
    static constexpr int kVerClassic = 3027;
    bool wallsClassic = false, curveAssist = true;   // (CURVE ASSIST the STANDARD from 0.3.31: the owner, 2026-12-13)
    float classicSpinBounce = 0.10f, classicMagnus = 1.5e-3f;
    float curveAssistDegBasic = 30.f, curveAssistDegAdvanced = 5.f, curveAssistPctBasic = 0.35f, curveAssistPctAdvanced = 0.10f;
    bool wallsClassicNow() const { return bouncesNow() && wallsClassic && matchVersion >= kVerClassic; }
    bool curveAssistNow() const { return bouncesNow() && curveAssist && matchVersion >= kVerClassic; }
    // AIM OFF WALLS (0.3.27; a player, 2026-11-24: AIM ASSIST "not behaving the way I'd expect coming off of surfaces";
    // the reference game's own, found by the research session's code pass): at a person's throw, AIM ASSIST flies the
    // throw and directions around it, within AIM ASSIST's own angle (aimAssistDeg), bounces and all, and keeps the one
    // whose path passes nearest a rival's chest (Game::aimOffWallsDir). A bank they were aiming near is helped to land;
    // a throw headed straight at them is turned as before (today's turn is the first tried, kept on a tie). Off by
    // default (the owner's rule for feel changes); a 0.3.26 player in the match: today's AIM ASSIST
    bool aimOffWalls = false;
    float aimOffWallsHorizon = 2.5f, aimOffWallsStep = 1.f / 30.f;   // (each try flown up to 2.5 s, in 1/30 s steps)
    int aimOffWallsBounces = 2;                                       // (and through two bounces at most)
    float aimOffWallsSubstep = 0.06f;                                 // (its tries' substep, 6 cm of flight; the game's 2 cm)
    float flightSubstep = 0.02f;   // (a flying ball's substep: 2 cm of its flight)
    bool aimOffWallsNow() const { return bouncesNow() && aimOffWalls && matchVersion >= kVerClassic; }
    // SHARP (0.3.33, AIM OFF WALLS' third step; the owner, 2026-12-23): the tries of AIM OFF WALLS and of CLASSIC's curve
    // help without two mistakes found that day: a try crossing the strike zone left its strike for the tries after it
    // (their ball drawn bigger than the throw's), and the players "out of the way" left a body low in the middle of the
    // court. Off until the owner has compared the two; it doesn't change which EFFORT level the options are (the CLASSIC
    // level can have it). Needs every game 0.3.33
    bool aimSharp = false;
    bool aimSharpNow() const { return bouncesNow() && aimSharp && matchVersion >= kVerClassicDeflect; }
    // STRIKE BY TOUCH (0.3.27, the owner, 2026-11-26: "any touch counts"; a player hit the zone and got no strike): a
    // strike when any part of the ball crosses inside the strike zone, not only its middle, a grown ball by its own
    // size: what the player sees is what counts (until then the middle,
    // inside strikeRadius(); the reference's own test was never recovered). Every room, every match; a 0.3.26 player
    // in the match: the middle, as their game counts it
    static constexpr int kVerStrikeTouch = 3027;
    float strikeGrace = 0.10f;   // (beyond touching: 10 cm, 2026-11-26)
    bool strikeTouchNow() const { return matchVersion >= kVerStrikeTouch; }
    static float gutterRadiusOf(int level) { static const float k[4] = {0.f, 0.12f, 0.25f, 0.40f}; return k[std::max(0, std::min(3, level))]; }
    bool feelStandard() const { return !naturalThrowNow() && !punchReturnsNow(); }
    float sideWallElasticity = 0.97f, bankFriction = 0.10f, knuckleFriction = 0.14f, bankTurnRate = 24.f;
    float shieldScale() const { return 1.f + 0.25f * (float)shieldSizeNow(); }
    // (CLASSIC, 0.3.33; the owner, 2026-12-23: "yes to ... the original size shield": the original blocks with the hull of
    // its shield's mesh, 73.9 x 53.0 x 6.0 cm, and shows a plate of 65.9 x 45.0: Researcher_Answers.md 13.4. Ours, every
    // other mode's, is its sweep box, 64 x 40 x 4)
    Vec3 classicShieldHalf = {0.265f, 0.03f, 0.3695f}, classicShieldSeen = {0.450f, 0.f, 0.659f};
    Vec3 shieldHalfNow() const {
        const float s = shieldScale();
        const Vec3& e = classicThrowNow() ? classicShieldHalf : shieldHalfExtents;
        return {e.x * s, e.y, e.z * s};
    }
    // BALL FEEL (the owner, 2026-11-17, from the BALL FEEL (TEST) switches: a room option, the host's, and its pick the
    // default): how the ball looks and feels, BALL_* bits. Drawing and haptics only: no rule (nothing in play, no FAIR
    // MATCHES version, not custom in the stats); a guest of an older host keeps its own
    int ballFeel = BALL_FEEL_DEFAULT;
    float scaleIncreasePerStrike = 0.25f;     // UProjectileLaunchParams.ScaleIncreasePerStrike
    int maxStrikes = 42;                      // MatchTuningData.MaxStrikes
    // Ball size per strike: the recovered +0.25 per strike for the first 4, then +0.05 per strike up to
    // maxBallScale (PORT: 0.25 x 42 would be an 11x ball). The ball grows smoothly into each new step.
    int fullScaleSteps = 4;
    float lateScaleIncreasePerStrike = 0.05f, maxBallScale = 3.0f, scaleGrowRate = 6.0f;
    // (0.3.27, the owner, 2026-11-26: "cap the size growth so that it can't expand past what our frame rate is geared
    // towards, i don't want dropped frames at 42 strikes in": 2.75x, the biggest measured on a Quest 3 that evening,
    // at 90 a second; reached at 19 strikes. A 0.3.26 player in the match: 3x, as their game grows it)
    float maxBallScaleNew = 2.75f;
    float maxBallScaleNow() const { return matchVersion >= kVerStrikeTouch ? maxBallScaleNew : maxBallScale; }
    // Your own ball can hit you once it has travelled away and is coming back (PORT, owner request); the point goes
    // to the opponent. selfHitGrace: seconds after a throw / return start / block (owner, 2026-10-27: a ball just blocked
    // could count against the blocker the moment it left the shield) before it can hit its owner.
    bool selfHitScores = true;
    float selfHitGrace = 0.35f;
    int maxBounces = 16;                      // UProjectileLaunchParams.MaxBounces
    // aim assist: Basic uses the BeginnerBrawl tuning ("medium"), Advanced the Brawl tuning ("low")
    float aimCorrectBasicDeg = 3.0f, aimCorrectAdvancedDeg = 1.5f;   // MaxAimCorrectionWithinThrowArcPlane

    // ---- projectile flight
    float elasticity = 0.9f;                  // PhysicsSettings.Elasticity
    bool bouncesChangeSpeed = true;           // PhysicsSettings.bBouncesCanChangeSpeedLimit
    float minSpeed = 1.0f;                    // PhysicsDiskMovementComponent.MinSpeed = 100 cm/s
    float projectileRadius = 0.10f;           // AProjectile ctor: CollisionMesh->SetSphereRadius(10)
    // Spin / Magnus. Field names, the Brawl MaxRotationalSpeed (30) and the presence of the effect are known
    // (FPhysicsDiskSettings: SimulateMagnusEffect, MagnusFactor, SpinBounceFactor, RotationalDecayPerSecond).
    // The integrator's exact formula/default coefficients are not yet recovered -> coefficients.
    float maxSpin = 30.0f;                    // UProjectileSpeedParams.MaxRotationalSpeed (Brawl) taken as rad/s
    float magnusFactor = 0.016f;              // a = magnusFactor * (spin x v)
    float spinWindow = 0.12f;                 // peak controller angular velocity over the last 0.12 s feeds spin
    float spinDecayPerSecond = 0.35f;         // RotationalDecayPerSecond
    float spinBounceFactor = 0.25f;           // SpinBounceFactor
    // Return
    // hitting the OPPONENT's back wall sends the ball back on a straight line aimed at the owner's position at
    // that moment (no further seeking) at ReturnSpeed. It can be caught, can hit the owner (point to the opponent, selfHitScores), or fly past into the owner's back
    // wall, where it dissolves and respawns rising from the floor spawner.
    float returnSpeed = 10.0f;
    float foulReturnSpeed = 16.0f;   // a fouled ball: to the wall and home again (owner, 2026-10-21: faster)
    // Short throws (owner request, as veteran players expect): a throw that has not crossed the owner's foul line and is slow
    // (below recallSpeed), heading back toward the owner, or still short after recallTime goes back to the spawner
    // (the idle spring pulls it home) instead of rattling round the owner's end.
    float recallSpeed = 2.0f, recallTime = 2.5f;
    // Stuck balls (players and owner, 2026-10-28; kept narrow, so play feels as veteran players know it): a flying ball that goes
    // less than stuckDistance along the court in stuckTime (looping in a corner, between floor and ceiling), or that
    // its bounces have slowed under recallSpeed anywhere (after slowGrace, so a soft block still drops nearby), goes
    // home, harmless, as a short throw does. A fouled ball keeps its own speed (at least foulMinSpeed) to its wall.
    float stuckDistance = 1.0f, stuckTime = 2.0f, slowGrace = 1.0f, foulMinSpeed = 5.0f;
    // Respawn the Pre_Spawn rings play (~1.5 s), then the
    // ball appears at LauncherTransform (15 cm) and the DampedSpring lifts it to IdleTransform (115 cm).
    // PORT tuning (owner): shorter hidden phase, slower and smoother rise with its own tracers + air-pressure sound.
    float spawnPreTime = 0.7f, spawnRiseTime = 0.9f, spawnLauncherHeight = 0.15f;
    // While hidden, the ball sits under the floor at y = -0.6 .. -0.3 (pre-spawn progress), so clients can
    // animate the spawner from the replicated position alone.
    float spawnDepth = 0.30f;

    // ---- hands
    // Offsets in OpenXR grip-local space (+X right, +Y up, -Z forward); UE (x,y,z) cm -> grip (y, z, -x)/100.
    float catchRadius = 0.125f, catchHalfHeight = 0.25f;   // BrawlCatcher.Collision capsule 12.5 / 25 cm
    // THE REACH ROUND THE FIST (two players' report, 2026-11-17: picking a ball up felt too small, "hard to tell where the
    // hitbox is"): a hand takes a ball within catchHalfHeight + the ball's radius of its catcher, 22 cm in front of the
    // controller, so a ball beside or just behind the fist was out of reach; a second reach as big round the fist
    // (fistReachOffset, grip space) takes those too. Catches are judged by the host, so it plays when every player's game
    // has it (FAIR MATCHES: kVerReach)
    Vec3 fistReachOffset = {0.0f, 0.0f, -0.04f};
    Vec3 catcherOffset = {-0.01f, 0.0f, -0.22f};           // CatcherTransform (22,-1,0) cm
    Vec3 launcherOffset = {-0.02f, 0.02f, -0.25f};         // LauncherTransform (25,-2,2) cm (throw physics)
    // THE CLASSIC HOLD (right hand; the left's mirrored): where the original holds the ball and its shield, on the hand
    // (the owner, 2026-12-22: "I want the placement of the ball to mirror the original games and make the gauntlets in
    // this mode make sense with that placement"). The original hangs both on the SteamVR controller pose plus its hand
    // offset (the researcher, Researcher_Answers.md sections 13 and 14): from the OpenXR grip, the held ball at (5.70,
    // -17.11, -3.83) cm and the blocking shape's middle at (15.19, -11.73, -4.06), turned -70.6 degrees about X. Here in
    // our hand's frame (main.cpp: the grip's place, the aim's turn, then the TUNING defaults), so the ball lies 9.5 cm off
    // the shield's middle on the hand's side. The 16:58 match's 37 launches agree with the ball's place: median miss 3.2 cm
    Vec3 classicHoldOffset = {0.0169f, -0.1127f, -0.1295f};
    Vec3 classicShieldPos = {0.1200f, -0.0772f, -0.1270f}, classicShieldRot = {-36.69f, 18.96f, -97.77f};   // (as shieldBackPos / Rot)
    Vec3 holdOffset = {-0.079f, 0.011f, -0.010f};         // where a held ball sits: in the fist (owner's TUNING export,
                                                          // 2026-10-19; was 15 cm out, before that the launcher point)
    Vec3 shieldOffset = {0.0f, 0.10f, -0.20f};             // ShieldTransform (20,0,10) cm, roll 180
    Vec3 shieldHalfExtents = {0.20f, 0.02f, 0.32f};        // BrawlShieldBP.SweepCollisionBoxDimensions (32,20,2) cm
    // Knuckle bumper = box fitted to the KnuckleShield_01 mesh as placed by KnuckleGuardTransform (10.5,0,0) +
    // BrawlKnuckleGuardVisual_BP.TempMesh (-9,0,0) right-hand grip-space centre / half extents below
    // (x is mirrored for the left hand). The face normal is grip -Z (the front of the fist). The original centre was
    // (-0.022, 0.010, -0.137); the owner moved the glass onto the fist with the TUNING tool (2026-10-18), and the
    // bumper goes with it (what you see is what hits). KNUCKLES ON THE FIST (two players' report, 2026-11-17: punches
    // felt like "the slider in pong, not like I physically punched the ball"): the gauntlets' fists, drawn in line with
    // the cuff since 11-16, have their front 3.4 cm out from the grip, and the bumper sat in front of them (2.8 to
    // 8.6 cm out: a ball turned some 5 cm before it reached the knuckles); now its front face is at the knuckles, the
    // same box, for every gauntlet look (the knuckle glass with it). Older games keep the old place (FAIR MATCHES:
    // kVerKnuckle; the host judges blocks)
    Vec3 knuckleOffset = {0.0f, -0.010f, -0.005f};
    Vec3 knuckleOffsetOld = {0.0f, -0.026f, -0.057f};
    Vec3 knuckleOffsetNow() const { return matchVersion >= kVerKnuckle ? knuckleOffset : knuckleOffsetOld; }
    Vec3 knuckleHalf = {0.064f, 0.048f, 0.029f};
    float knuckleRadius = 0.07f;                           // used for glow rendering only
    // Deflections treat the guard / shield as a moving surface: v_out = reflect(v_in - v_hand) * restitution + v_hand,
    // so a still fist returns the ball and a punch adds the fist's speed
    float deflectRestitution = 0.9f;
    float handVelWindow = 0.045f;                          // short window for punch velocity
    float shieldAimAssistBasicDeg = 8.0f, shieldAimAssistAdvancedDeg = 2.0f;   // ShieldDeflectionAimAssistDegrees
    float knuckleAimAssistDeg = 8.0f;                      // BeginnerBrawl KnuckleGuardsAimAssistDegrees
    // strike zone a 70 cm ring 0.6 m behind the player, 1.28 m up, facing the court.
    float strikeZoneRadius = 0.70f, strikeZoneBack = 0.60f, strikeZoneHeight = 1.28f;
    // shot clock runs while your ball is in your end, resets when you throw past your foul line;
    // once expired the opponent gets an automatic strike each time they throw successfully. Duration.
    bool useShotClock = true;                 // UProjectileLaunchParams.bUseShotClock default true
    // READY UP (0.3.14, owner 2026-11-03: the bots are always ready, so a room for four started on its own around
    // people still finding their place): every person in the tank presses A first. The host sets it in rooms for four.
    bool readyUp = false;
    float shotClockSeconds = 10.0f;
    // shield placement on the hand (cycled live for on-device tuning; 0 = BrawlLancerBP ShieldTransform mapping)
    int shieldPlacement = 1;   // user report on Quest 3: placement 0 (above) is on the wrong side of the gauntlet
    // placement 1 (the default): on the back of the hand, right-hand grip space (left mirrored); pitch / yaw / roll in
    // degrees (gripEuler). The owner's TUNING export (2026-10-18; was (0.07, 0, 0.01), roll -90 only). Live in
    // developer mode: SETTINGS > TUNING.
    Vec3 shieldBackPos = {0.076f, -0.024f, -0.122f}, shieldBackRot = {-20.0f, 19.1f, -90.6f};   // owner's export 2026-10-19

    // ---- match flow
    float countdown = 3.0f;
    // Match start between two people (owner, 2026-10-16, as veteran players know it): both join in the centre of the court; a fist
    // bump with the triggers pulled sends them to their ends at once, or the countdown does it after meetTime.
    // 0 = no meeting (the practice bot never meets).
    float meetTime = 10.0f;
    float meetSpot = 0.45f;          // each player stands this far from the centre line (heads ~0.9 m apart)
    // a fist = the segment from the back of the hand to the knuckles you see (grip frame; the visible fist front is 6-7
    // cm in front of the grip). Two closed fists whose segments come closer than fistBumpGap = a bump. (Measuring the
    // grips, then the original knuckle-glass point 13.7 cm out, both missed real bumps on 2026-10-17.)
    Vec3 fistBack = {0.0f, 0.0f, 0.03f}, fistFront = {0.0f, 0.0f, -0.065f};
    float fistBumpGap = 0.11f;
    // The meeting point (owner, 2026-10-28): a ring for each player over the centre line, at chest height between the
    // two. A fist closed inside its ring lights it (offered). A bump counts only between two fists in their rings, one
    // of them offered for meetOfferTime first: one person offers, the other meets it; nobody can force the start.
    float meetRingRadius = 0.22f, meetRingDepth = 0.16f, meetRingX = 0.07f, meetOfferTime = 0.2f;
    float bumpPause = 0.8f;          // after the bump: the confirmation (buzz, sound, FIST BUMP!) before the move
    float roundSummaryTime = 4.0f;

    // ---- body hit volumes; torso offset below the head
    float headRadius = 0.12f, torsoRadius = 0.165f, torsoTop = 0.25f, torsoBottom = 0.85f;
    // CLASSIC's body (0.3.33; the owner, 2026-12-22: "a 1 to 1 experience with classic"): Game::classicBodyTouches. The
    // bots' own reckoning of a body keeps a capsule: as wide and as low as the CLASSIC one
    float torsoRadiusNow() const { return classicThrowNow() ? 0.201f : torsoRadius; }
    float torsoBottomNow() const { return classicThrowNow() ? 0.62f : torsoBottom; }

    // ---- practice bot its level (botSkill below; practice MATCH OPTIONS), and its body. A person's reach and
    // shoulders, as the avatar draws them: each wrist (grip-local botWrist) stays within botArm of its shoulder (head +
    // botShoulder in the head's frame; x mirrored for the left), so the drawn arm never stretches (tests check it
    // against the avatar rig); its head moves within botBodyRange (sideways, down, toward the court) by stepping,
    // leaning and ducking.
    int botLevel = 2;
    // BOT WINS (developer mode only, the owner, 2026-11-27: "add the setting to always pick it"): which victory a bot that
    // wins a match plays (PlayerState::botWinKind; -1: its own choice, by the moment the win comes). Set by the app each
    // frame from its developer setting; never sent (bots run on the host)
    int botWinForce = -1;
    float ropeBackOut = 0.12f;  // THE ROPE: its hands this much wider as they pass behind it (m; pictures: --rope)
    bool ropeOwnWrists = true;  // THE ROPE: its wrists from its own arms (armTurn), or the players' recorded grips
    // MATCH MY LEVEL (owner, 2026-10-26): instead of botLevel, a level between 0 (ROOKIE) and 5 (UNBEATABLE) that
    // follows the player: up botMatchStep each time the person scores against the bot, down each time the bot scores
    // (close matches: it settles where both score about as often)
    bool botAdapt = false;
    // BOT STYLE (the owner, 2026-11-17: a bot option with its level, any match, shields or not; Game::brawler): 0 BRAWLER,
    // 1 DUELLIST. In the two-player rooms (the SQUARE, DIAMOND); the four-player rooms' bots play as they did
    int botPlay = 0;
    float botMatch = 2.f, botMatchStep = 0.15f;
    bool botMeet = false;   // practice: meet the bot in the centre for a fist bump first (owner, 2026-10-27; the game turns it on by default, settings.cfg cfgver 10, and DEFAULTS puts it back on: main.cpp)
    // BOT IDLE MOTION (0.3.26): its breathing, drift, glances, taunts and victory poses (off: as before 0.3.26; the
    // tests' measurement of each level with and without it)
    bool botIdle = true;
    Vec3 botShoulder = {0.18f, -0.295f, 0.04f}, botWrist = {0.04f, 0.047f, 0.122f};
    float botArm = 0.52f, botHandAccel = 40.f;   // (0.52: room for the shoulder lifting with a raised arm)
    Vec3 botBodyRange = {1.0f, 0.50f, 0.35f};
};

// The practice bot's levels (owner, 2026-10-26): it always moves like a person (reaction time, hand and body speed,
// arm's reach), and the levels differ in skill within those limits. UNBEATABLE reads every ball's real flight (walls,
// spin) and answers it with what it can reach in time: shield, knuckle guard or dodge; its throws are tried out first.
struct BotSkill {
    const char* name;
    float reaction;             // seconds from seeing a ball to the first move
    float defend;               // chance it does something about a ball coming at it
    bool readsFlight;           // reads curves and bank shots (else it expects a straight line, re-read as it comes)
    float readError;            // metres its read of the ball's path is off
    float handSpeed;            // m/s: its fastest hand move (blocking, reaching, catching)
    float bodySpeed, bodyAccel; // m/s, m/s^2: stepping, leaning and ducking
    float throwHand;            // m/s: the hand speed of its throws (through the real launch-speed mapping)
    float aimError;             // metres
    float holdMin, holdMax;     // seconds it holds the ball before a throw
    float catchChance;          // its own ball coming back
    bool planShots;             // tries out throws (direct, curved, banked) on a copy of the game and picks the best
    bool guardsStrikes;         // also blocks balls heading for its strike zone
    float slap;                 // chance it sends its returning ball straight back as it catches it (the slap shot)
    bool hunts;                 // its attack plan (testers 2026-10-30): strikes first, through the ring beside you, left and
                                // right in turn (curved round you when your body is in the way); one throw in seven at where
                                // you usually stand; with 3 strikes or more (a big, fast ball), nearly every throw at you,
                                // mostly straight, some off a side wall. Its throws go exactly where it aims (no aim assist)
    float shaped;               // SPEKKIOCT, 2026-12-01 (they "do not hit the walls and do curve shots as often or frequently
                                // as humans do"; the owner: "way less frequency on the straight shots"): the share of its
                                // throws at a person curved or off a side wall (the levels that hunt: their shapes' table)
};
constexpr int kBotLevels = 6;
// how the bot holds its hands when it has nothing to do (owner, 2026-10-27: more than the one "kitten hands"): one
// picked at random each match (ROOKIE and AMATEUR: only the open ones, KITTEN, RELAXED, MONKEY: a guard blocks by
// itself). KARATE bows at the fist bump.
enum : int { STANCE_KITTEN, STANCE_RELAXED, STANCE_BOXER, STANCE_KARATE, STANCE_MANTIS, STANCE_MONKEY, kBotStances };
const char* botStanceName(int stance);
const BotSkill& botSkill(int level);
BotSkill botSkillAt(float level);   // between two levels: their numbers blended (the name and yes-or-no skills: the nearer)

struct HandInput {
    Pose grip;          // controller grip pose in world (app) space
    Vec3 angVel;        // controller angular velocity in world space (rad/s), from XrSpaceVelocity
    bool tracked = false;
    float trigger = 0;
    float squeeze = 0;
    // BARE HANDS (0.3.29): hand tracking stands in for this hand's controller (main.cpp readBareHands). Sent with
    // tracked (Net): older builds read it as tracked; the host plays the hands rules for the player (stepFrame)
    bool bare = false;
    // RELEASE: SWING on this bare hand (its player's HAND SETTINGS): under the hands rules its throw is measured over
    // Tunables::swingThrowWindow (Game::handVelocity). Sent with tracked too; a game without it reads it as bare
    bool swing = false;
    // EVERYONE'S OWN CONTROLLER (0.3.33): the kind in this hand (ctl_kinds.h), drawn in its gauntlet on everybody's screen;
    // 0 not known (an older version, a bot). Drawing only: nothing of the game's goes by it
    uint8_t ctl = 0;
    // AT REST (0.3.30): drawing only, never sent or recorded: an untracked hand posed hanging at its side
    // (avatar::restingHands), its arm drawn down and its glove on
    bool resting = false;
    // THE WRIST MEETS THE ARM (issue #36): drawing only, never sent or recorded: this hand holds its player's ball (main.cpp
    // atRest), so its gauntlet stays on the ball (avatar::handShift)
    bool holding = false;
};

// Avatar look indices into the option tables in avatar.cpp. Travels with every input so the
// opponent and spectators see it (16 bytes, sent raw).
struct AvatarDesc {
    uint8_t suit = 0, build = 1, hair = 2, hairColor = 1, headgear = 0, visor = 1, visorTint = 0, mask = 0;
    uint8_t pattern = 1, primary = 0, secondary = 1, glow = 0, skin = 2, lower = 0, body = 0, gauntlet = 0;   // lower: shorts (0 = waist up); body: 0 masc, 1 fem
};
static_assert(sizeof(AvatarDesc) == 16, "AvatarDesc is sent raw");

struct PlayerInput {
    Pose head;
    bool headTracked = false;
    HandInput hand[2];   // 0 = left, 1 = right
    bool buttonA = false;   // restart / ready
    AvatarDesc avatar;   // cosmetic only; the simulation ignores it
    // HAND TIMES (2026-11-11): online, on the host, when the player's own headset took this sample, on the host's game
    // clock (-1: now, as for the host's own hands, bots, offline and older players). The hands' history (throw speed,
    // a shield's or knuckle guard's swing) is timed by it, so packets arriving unevenly don't change how fast a hand
    // seems to move. Not sent: the host sets it from the input message's clock (Net)
    float sampleT = -1.f;
};

enum class BallState : uint8_t { Spawning, Idle, Held, Flying, Dead, Returning };
// Meet (appended, so older builds keep their numbers): two players start a match face to face in the centre
enum class MatchState : uint8_t { WaitingForPlayers, Countdown, InProgress, RoundSummary, MatchSummary, Meet };
enum class EventType : uint8_t { Spawn, Grab, Throw, ThrowFail, Bounce, ShieldBlock, ShieldBreak, HitPlayer,
                                 Returned, Caught, Foul, RoundStart, RoundEnd, MatchEnd, Countdown,
                                 KnuckleBlock, Recharge, Strike, Overtime, SpawnRise, FistBump,
                                 LeadChange,     // (FOUR CORNERS: a new team leads; value = that team)
                                 Knockout,       // FIREBALL BLITZ: player out (hand: who did it; value: how many are left)
                                 Fizzle,         // ... a fireball spent (player: whose)
                                 RingClose };    // ... the room is about to close in (value: seconds)

// the event's name (logs, sound mapping). One table for everything: two private copies once fell behind the enum
// and a new event (FistBump) read past their end and crashed both headsets. Unknown values give "?".
const char* eventName(EventType t);

struct GameEvent {
    EventType type;
    int player;     // owning / affected player (MatchEnd: the winning team; two players: the winner)
    int hand;       // hand index where relevant (-1 otherwise)
    Vec3 pos;
    float value;
    int ball = -1;  // hits, strikes, blocks: the ball (its owner's index) behind it; -1 otherwise. Not sent: host only
};

// One match's counts for the community statistics (the host keeps them from its events; sent when a match between two
// people ends). THROW ACCURACY is literal (owner, 2026-10-26; GitHub #14, astrobleem): a throw counts on target at most
// once, at its first hit, strike or block. A ball the other player blocked or punched back is their return: a point it
// scores counts in hits and in returnHits, never as a throw on target. Your own ball hitting you, a foul's strike and the
// shot clock's automatic strike are nobody's shot.
struct MatchTally {
    uint16_t throws = 0, onTarget = 0, hits = 0, blocks = 0, faced = 0, catches = 0, strikes = 0, returnHits = 0;
    float topSpeed = 0;
};
// Four players (0.3.23; the owner, 2026-11-20: "four player stats don't appear in crowd.aftersparc either when it's four
// corner or fireball blitz"): the same counts for each of the four, for The Crowd's page (careers stay one-on-one). With
// two players the one attacking is always the other; with four it is whoever threw or returned that ball last
struct StatCounter {
    MatchTally s[kMaxPlayers];
    int np = 2;                     // (the match's players: set by whoever counts, before its events)
    void add(const GameEvent& e);   // Throw, HitPlayer, Strike, ShieldBlock, KnuckleBlock, Caught (others: ignored)
private:
    struct Shot { int by = -1; bool thrown = false, counted = false; } shot_[kMaxPlayers];   // the attack each ball carries
};

struct Ball {
    BallState state = BallState::Spawning;
    Vec3 pos, vel, spin;        // spin: angular velocity (rad/s, world)
    // BANK ASSIST (BOUNCES, 0.3.22): its turn still to come (the axis times the radians left), and whether a bounce
    // may still plan one (a player's own throw, until one is planned)
    Vec3 bankTurn;
    bool bankAimPending = false;

    float speedLimit = 0;
    float timer = 0;
    float catchFrom = -1;       // HANDS: the game time its thrower, on hands, can catch it again (recatchDelay after the throw)
    int heldHand = -1;
    int instigator = -1;        // who threw / last deflected it (decides scoring and zone rules)
    bool charged = true;        // powers the holder's shield; drained by a block, recharged past the foul line
    bool scored = false;
    bool rechargePending = false;
    int bounces = 0;
    float scale = 1.f;          // grows with strikes against the opponent
    // a foul (owner, 2026-10-21): the ball no longer dissolves. It bounces on, off the wall it is heading for, then
    // flies home to its launch spot (homing), harmless all the way; fouled = still before that wall
    bool fouled = false, homing = false;
    bool juggling = false;      // KNUCKLE RETURNS: CLASSIC: off its owner's guard, on its way back to their spawner
    float quietUntil = -1;      // (CLASSIC: the game time until which nothing blocks it)
    float progX = 0, progT = 0;   // stuck balls: where along the court (x) it was at progT (its timer), last metre on
    float progZ = 0;              // (four players: across the room too)
    // CATCHES ONLINE: the game time it reached its owner, a player who isn't hosting, on its way back (-1: not). The
    // hit waits there for their round trip, in case their catch of it, as they saw it, is still on its way
    float hitWaitAt = -1;
    // BLOCKS ONLINE: the game time it reached a player who isn't hosting and could still block it (a shield or knuckle
    // guard up), blockWaitBy; held there for their round trip in case their block, as they saw it, is on its way.
    // blockWaitVel: how it was flying (a late block deflects it from where it met it)
    float blockWaitAt = -1;
    int blockWaitBy = -1;
    Vec3 blockWaitVel;
};

// one point of a ball's expected flight (Game::predictBall): the step (its game time) whose move brings the ball here
// (the first point: the ball as it is, where the step before left it), where, how fast; strike: it crossed the
// reader's strike zone ring on the way here; the whole ball then (a tryout starts from it)
struct BallPathPt { float t; Vec3 pos, vel; bool strike; Ball ball; };
// the bot's read of a flight. Not copied with the game: the copies (the bot's tryouts) don't need it
struct BallPath : std::vector<BallPathPt> {
    BallPath() = default;
    BallPath(const BallPath&) {}
    BallPath& operator=(const BallPath&) { clear(); return *this; }
};
enum : int { BOT_NONE, BOT_SHIELD, BOT_KNUCKLE, BOT_DODGE, BOT_CATCH };

struct HandState {
    Vec3 hist[64];
    Vec3 angHist[64];
    Pose gripHist[64];
    float histT[64];
    bool histSeen[64] = {};     // HANDS: the hand was tracked for that sample (on hands a throw is measured only from those)
    int histN = 0, histHead = 0;
    bool shieldUp = false;
    bool knuckleUp = false;
    float prevTrigger = 0;
    float releaseT = -1;   // (THE CLASSIC THROW: the hand's sample time when the trigger let go; the launch classicSpinHalf on)
    float heldT = -1;      // (... and when it took the ball: a SLAP SHOT's speed counts from there, Game::handVelocity)
};

struct PlayerState {
    PlayerInput in;
    // HANDS (0.3.27): playing with hands, the hands rules (recatchDelay, handsReach). Set by the host for each player on
    // bare hands (0.3.29, main.cpp stepFrame: the player's input says which hands are bare) and sent to the guests in
    // STATE, so they look ahead as it plays; an older host sends none (none of them)
    bool onHands = false;
    HandState hands[2];
    Ball ball;
    int score = 0;          // points (this round in Advanced)
    bool ready = false;     // READY pressed (A) before the match (Tunables::readyUp; a bot always is)
    int roundWins = 0;
    int strikesAgainst = 0; // strikes the opponent holds against this player
    int strikesFor = 0;     // four players: the strikes this player holds (its ball grows with them); lost when hit
    int health = 0;         // FIREBALL BLITZ: hits left (0: out)
    uint16_t fireSeen = 0, fireAct = 0;   // FIREBALL BLITZ's bots: the fireballs (bit owner * 3 + k) noticed, and dodged
    Vec3 botDodge;                       // ... where it stepped to, and until when it stays there
    float botDodgeUntil = -1;
    float shotClock = 0;    // seconds remaining on this player's shot clock
    bool isBot = false;
    // bot (Game::stepBot)
    int botLevel = -1;          // -1: tun.botLevel (the lobby's bots choose their own)
    int botStance = -1;         // STANCE_* (-1: picked as its first step of a match; no guard below PRO)
    float botBow = 0;           // 0 upright .. 1 bowed (KARATE, at the fist bump)
    int botBumpHand = 1;        // the hand it bumps with (kept unless their fist is clearly on its other side)
    float botSteady = 0;        // 0 bobbing as its stance does .. 1 still (it steadies its head while it watches a ball)
    // BOT IDLE MOTION (0.3.26; the owner, 2026-11-22: "idle animations for the bots to help make them less stiff between
    // shots"; "taunt if someone isn't throwing and victory poses also"). Its head turns as it glances about (drawn and
    // sent: botLook), while its rules keep the way it faces (botFace: what its head's turn always was)
    Quat botFace, botLook;
    bool botFaceSet = false;
    float botIdle = 0;          // 0 busy (a ball to watch, a throw, the fist bump) .. 1 at ease between shots
    float botStall = 0;         // how long the one it aims at has held their ball without throwing (a taunt from 4 s)
    float botTaunt = 0;         // 0 its guard .. 1 taunting
    float botCheer = 0;         // a point won: its fist pump's time left (seconds)
    int botScoreSeen = -1;      // its score as last seen (it went up: a point won)
    // (0.3.26, the owner's test: "a little variety"): which celebration, chosen by the moment it comes: a point's
    // (0 fist pump, 1 double pump, 2 a point at them, 3 a clap), a match's (0 its stance's own, 1 AIR GUITAR, 2 RAISE
    // THE ROOF, 3 THE ROPE); botWonSeen: the match won, as last step (a new win chooses)
    int botCheerKind = 0, botWinKind = 0;
    bool botWonSeen = false;
    float botProp = 0;          // AIR GUITAR's guitar: 0 none .. 1 in its hands (Game::botGuitar; drawn only; the host's
                                // in the snapshot's last byte, so guests and spectators see it)
    float botRope = 0;          // THE ROPE's rope: 0 none .. 1 turning (Game::botRopeShape; drawn only; the host's in
                                // 0.3.27's own byte of the snapshot)
    float botTimer = 0;         // until its next throw
    Vec3 botBody, botBodyVel;   // its head's offset from where it stands (steps, leans, ducks), and that offset's speed
    float botTurn = 0;          // PIVOT AND REACH (0.3.27): its shoulders' turn into a block (rad, about up; + to its left)
    Vec3 botHand[2], botHandVel[2];   // its grips, moving at a person's speed
    // its hands' turn: as drawn (botHandQ: what the game shows and sends, turned with the arm through a throw, the owner
    // 2026-11-19), and as the rules have it (botPhysQ: catching, launching, holding, the shield and the knuckle guard,
    // its own tryouts: as before, the guard's turn through a throw too; the two are the same but in a throw)
    Quat botHandQ[2], botPhysQ[2];
    bool botHandSet = false;
    // the balls it watches: [0] the opponent's, [1] its own. Each read: the path (Game::predictBall, or a straight
    // line), when it noticed, whether it acts, and its answer (BOT_*)
    struct BotRead {
        int mode = 0;           // 0 nothing to watch, 1 a ball coming at it (an attack), 2 one it threw or deflected coming back
        BallPath path;
        float noticeT = -1, readT = -1;
        bool act = false, catchIt = false;   // it does something about it (block, punch, dodge); it goes for the catch
        Vec3 err;               // its misread (lower levels)
        bool full = false;      // the read reaches its whole horizon (the ball still flying at its end)
        int tuck = -1;          // a dodge with this hand (its shield up) pulled in to its side, out of the ball's way
        bool again = false;     // its plan ran out of tryouts this step: it goes on with it the next
        int hands = -1;         // its shields up when it planned (bits by hand): a change, a new plan
        bool otherBusy = false; // (its own ball) an attack in the air meanwhile: once that's over, its plan tried again
        std::vector<std::pair<uint32_t, int8_t>> tried;   // this read's tryouts so far (which answer, how it went)
        Vec3 rel[2];            // where its hands hold still (from its head) while it watches the ball (as planned)
        Quat relQ[2];
        int owner = -1;              // whose ball it is (read 0: the attack it watches; four players: the most urgent)
        int plan = 0, hand = -1;
        float hitT = -1;             // when the ball would reach its body (or, missing it, its own hands where they are)
        Vec3 grip, body;             // the grip (block, catch) it moves to; its body offset (where it stands, or its dodge)
        Quat gripQ;
        float turn = 0;              // a block's turn of its shoulders (PIVOT AND REACH; rad, + to its left)
        bool homingWait = false;     // (RETURNS: HOMING) its catch's hand stays where it is until it's time to go
    } botRead[2];
    int botThrow = 0;                      // 0 holding, 1 winding up, 2 swinging
    bool botSlap = false;                  // the swing is a slap shot (it goes on whatever comes at it)
    int botIntent = 0;                     // BotSkill::hunts: this throw is for a strike (0) or at the player (1)
    bool botPounce = false;                // BOT STYLES, ADVANCED's duellist: throwing now, at an opponent without a shield
    int botStrikeSide = 1;                 // ... the side of the ring the next strike goes (it alternates)
    int botStyle = 0;                      // ... this throw's shape (straight, curved, off a wall, curved off a wall, off the floor,
                                           // a lob off the ceiling)
    bool botPre = false;                   // ... its slap's shape being planned while its ball comes back to it
    Vec3 botOppSpot;                       // ... where its opponent usually stands (a slow average of their head)
    bool botOppSpotSet = false;
    float botThrowT = 0;
    Vec3 botShotDir, botShotSpin;          // the throw it will make, and how good it looked (planned shots)
    float botShotScore = -1e9f;
    // SPEKKIOCT's shapes (2026-12-01), at a person only (bots at bots throw as before: their matches score as they did):
    // this ball's throw curved or off a wall if one of those works (BotSkill::shaped), and the throw chosen off a wall
    // (as for a curve, no AIM ASSIST: it turned a bank back toward the player; off the floor or the ceiling too)
    bool botShapeFirst = false, botShotBank = false;
    int botPrefKind = 0;                   // ... and which shape this ball's is to be: 0 off a wall, 1 curved, 2 off the
                                           // floor, 3 a lob off the ceiling (35, 35, 15, 15 %; ALL-STAR's tries favour it)
    int botShotsTried = 0;
    int botTarget = -1;                    // four players: whom it throws at next (-1: to choose)
    // TRAINING's coach (a bot): it throws only when told (fire), exactly the throw it is given, from `from` with the
    // hand it holds the ball in (it takes it with `hand`); watch false: it stands still, defending nothing
    struct Coach {
        bool on = false, fire = false, watch = true;
        int hand = 1, stance = STANCE_RELAXED;
        Vec3 from, dir, spin;
        float speed = 8.f;
    } coach;
};

class Game {
public:
    Tunables tun;
    PlayerState pl[kMaxPlayers];
    int np = 2;                 // the players in this match (tun.players, taken at reset)
    MatchState match = MatchState::WaitingForPlayers;
    // (APPLY NOW & START NEW MATCH, 0.3.30: how many matches the host has ended for new rules, a count kept through a
    // reset and sent in the snapshots, so its guests can say why the match started again)
    uint8_t rulesRestarts = 0;
    float stateTimer = 0;
    bool meetBumped = false;    // host: the fist bump happened; the short pause before both go to their ends
    float roundClock = 0;       // Basic: match clock; Advanced: unused (no time limit)
    bool overtime = false;
    int round = 0;
    int lastRoundWinner = -1, matchWinner = -1;
    // FIREBALL BLITZ: each player's fireballs in the room (BallState::Dead: none), who started the match (bit p), who
    // stands in the ring now (the room's layout: players knocked out keep their place, outside it), when it closes in
    // next (-1: not), and its walls (their distance from the centre)
    static constexpr int kMaxFire = 3;
    Ball fire[kMaxPlayers][kMaxFire];
    uint8_t startMask = 0, ringMask = 0;
    float ringCloseAt = -1, ringApothem = 7.5f;
    int lastKnockBy = -1;
    int octCap = 4;   // FIREBALL BLITZ: how many places play (the app: practice's PLAYERS; 4 in a room, whatever practice said)
    // NEW BOT (0.3.23; the owner, 2026-11-20: "a randomize new bot button to give them a random stance ... and a
    // different outfit ... hosts may not want it to change so we need a push to change button"): the bots' stances come
    // from this (each corner its own), the same every match until NEW BOT gives a new one; 0: a new stance each match,
    // at random (as before; the tests). The app keeps it (settings) and makes the outfits from it too
    uint32_t botLook = 0;
    int botStanceFor(int p, float level) const;   // the stance botLook gives corner p's bot at that level
    bool octagon() const { return arenaKind == ARENA_OCTAGON; }
    bool alive(int p) const { return !octagon() || (((startMask >> p) & 1) && pl[p].health > 0); }
    int fireLimit() const { return tun.fireBalls >= 4 ? tun.rapidLimit : std::max(1, std::min(kMaxFire, tun.fireBalls)); }
    int fireCount(int p) const;
    int aliveCount() const;
    void layoutRing(uint8_t mask);   // the players in `mask` evenly round the ring for that many (their starts, tees)
    // a fireball's flight to a body whose head is at `head`, nothing in its way: when it touches it (-1: it doesn't
    // within `horizon` s, or fizzles first)
    float fireHitTime(const Ball& b, const Vec3& head, float horizon) const;
    std::shared_ptr<const ArenaData> arena;
    std::vector<GameEvent> events;

    void setArena(const std::vector<CollisionTri>& tris);
    void rngSeed(uint32_t seed) { rng = seed ? seed : 1u; }   // (the bot's chances; tests vary them)
    void reset(bool player1IsBot);
    void resetWithBots(uint32_t botMask);   // bit p: player p is a bot (four players: any of them)
    // Advance the simulation. `in` (np entries) is overwritten for bot players.
    void step(float dt, PlayerInput* in);
    // teams: two players are each their own; FOUR CORNERS by tun.teamMode, and FIREBALL BLITZ too when the room can
    // play in teams (0.3.24: Tunables::blitzTeamsNow; else everyone for themselves). Rivals: different teams; friendly:
    // two players on the same team (never in a free-for-all). FIREBALL BLITZ plays in teams only when the players who
    // start (startMask: everyone until the countdown) are on both of them; else everyone for themselves (review
    // 2026-11-21: practice's PLAYERS: 2 in 2 V 2, or a room's THE ONE in an empty corner, put everyone in one team, and
    // the match ended the moment it began)
    int teamsNow() const {
        if (octagon() && !tun.blitzTeamsNow()) return TEAMS_FFA;
        const int m = std::max(0, std::min(2, tun.teamMode));
        return octagon() && m != TEAMS_FFA && !bothTeams(m, startMask) ? TEAMS_FFA : m;
    }
    // whether the players in `mask` are on both teams of team mode m (2 V 2: corners 0, 1 against 2, 3; 3 V 1: THE ONE
    // against the rest)
    bool bothTeams(int m, uint8_t mask) const {
        unsigned seen = 0;
        for (int p = 0; p < np; ++p)
            if ((mask >> p) & 1) seen |= 1u << (m == TEAMS_2V2 ? (p < 2 ? 0 : 1) : (p == tun.theOne ? 1 : 0));
        return seen == 3u;
    }
    int team(int p) const;
    int teamCount() const { return np == 2 ? 2 : teamsNow() == TEAMS_FFA ? 4 : 2; }
    bool friendly(int a, int b) const { return a >= 0 && b >= 0 && a < np && b < np && a != b && team(a) == team(b); }
    int teamsIn() const;         // FIREBALL BLITZ: how many teams (everyone for themselves: players) still have someone in
    int maxHealth(int p) const;  // FIREBALL BLITZ: the health p starts a match with (3 v 1's THE ONE: three times HEALTH)
    int teamScore(int t) const;
    int leader() const;          // the team ahead on its own (-1: level at the top)
    bool rivals(int a, int b) const { return a >= 0 && b >= 0 && a != b && team(a) != team(b) && alive(a) && alive(b); }
    Vec3 facing(int p) const;    // flat, from the player's start toward the centre
    // each end's foul line, from the centre (the arena's, moved by the FOUL LINE option in the classic room)
    float foulLine() const { return tun.foulLineX - (arenaKind <= ARENA_CLASSIC && np == 2 ? tun.foulMove() : 0.f); }
    int strikesHeld(int p) const { return np == 2 ? pl[1 - p].strikesAgainst : pl[p].strikesFor; }
    // a return's speed to its owner p: returnSpeed, and with STRIKES: RETURNS ONLY (0.3.32) 0.5 m/s more for each of p's strikes
    float returnSpeedOf(int p) const { return tun.returnSpeed + tun.returnPerStrike() * (float)strikesHeld(p); }
    // the rival a ball leaving `from` along `dir` is aimed at most nearly (two players: the other one)
    int aimTarget(int p, const Vec3& from, const Vec3& dir) const;
    // TRAINING: aim assist for p's throws toward the nearest of these points (the targets) instead of a rival
    std::vector<Vec3> aimAt[kMaxPlayers];
    Vec3 assistDir(int p, const Vec3& from, const Vec3& dir) const;
    Vec3 curveAssistSpin(int p, const Vec3& from, const Vec3& dir, float speed, const Vec3& spin) const;   // CURVE ASSIST (0.3.27)
    // how far a ball thrown at vel with spin (capped at maxSpin) has bent off its line once dist metres on, the game's
    // own flight with no surfaces (THE THROW LOG, 0.3.29: a throw's spin as its bend)
    Vec3 bendOver(const Vec3& vel, Vec3 spin, float dist) const;
    // AIM OFF WALLS (0.3.27): the direction, within aimAssistDeg of the throw's own `raw`, whose flight passes nearest a
    // rival's chest; `straight` (today's AIM ASSIST turn) the first tried and kept on a tie
    Vec3 classicCurveSpin(int p, const Vec3& from, const Vec3& dir, float speed, Vec3 spin) const;   // THE CLASSIC THROW's curve help (0.3.33)
    Vec3 aimOffWallsDir(int p, const Vec3& from, const Vec3& raw, const Vec3& straight, float speed, const Vec3& spin) const;
    mutable float aimOffWallsMs = 0.f; mutable float curveHelpMs = -1.f;   // (its last search's time, for the game's log: what it costs on a headset)   // where aim assist turns p's ball toward (unit)
    // TRAINING (and tests): p's ball thrown from `from` as a hand would (a Throw; aim assist unless !assist)
    void serve(int p, const Vec3& from, const Vec3& dir, float speed, const Vec3& spin, bool assist = true);
    void respawnBall(int p) { spawnBall(p); }
    void parkBall(int p);   // out of play, hidden under its spawner, until served or respawned
    // HOST HANDOFF (0.3.13): a match taken over from the old host's snapshot goes on from here. Snapshots don't carry a
    // ball's spin or bounces, so balls in the air go back to their throwers (fireballs fizzle), and a match being played
    // counts down again before it picks up; scores, the clock, the round, health and the ring stay as they were.
    void resumeAfterHandoff();
    // where p's ball goes if served so now, nobody in its way (every body and hand out of it), for up to `horizon`
    // seconds in steps of dt; ends where it stops flying (a returning ball: its first point)
    void trialFlight(int p, const Vec3& from, const Vec3& dir, float speed, const Vec3& spin, bool assist, float horizon,
                     float dt, std::vector<BallPathPt>& out) const;
    // BALL LOOK-AHEAD (owner, 2026-11-04: a match against a player on the other side of the world, a 245 ms round trip; as the one not
    // hosting, "I saw the ball leave my hand late and his ball arrive later than it really did"). A player who isn't
    // hosting calls this after each snapshot: the balls are drawn `lead` seconds (the round trip) ahead of it, where the
    // host will have them when this player's hands get there, so a block made against what you see lands; and your own
    // throw leaves your hand the moment you let go (launched here from your hand as the host will launch it). Display
    // only: the host still decides every throw, block and point. A guess it disagrees with (it blocked or caught the
    // ball) glides over to the real flight (a big one snaps). Two players; and from hosts on 0.3.24, four in FOUR
    // CORNERS (the host's clock and the balls' spin: ahead.snapNow) and FIREBALL BLITZ's fireballs (their spin and
    // bounces and the clock: ahead.fireKnown; my throw a fireball at once, in the slot the host will put it in).
    // false: it did nothing (an older host's four players), and guestFrame has the frame instead
    bool lookAhead(int local, float lead, float dt);
    // A GUEST'S FRAME WITHOUT IT (BALL LOOK-AHEAD off, astrobleem's reports on 2026-12-26; also waiting or watching, local
    // -1): the clock runs, my hands' movement is kept and the ball I hold is drawn in my hand. Without these the held
    // ball had no buzz, a shield caster never extended, and the held ball trailed the hand by a round trip. The balls in
    // flight stay as the host's snapshots have them
    void guestFrame(int local, float dt);
    void knowFlights(float lead);
    struct Ahead {
        bool mine = false;          // my throw, flying here since I let go, until the snapshots show it
        float mineAt = 0;
        Ball mineBall;              // ... as launched
        bool mineHost = false;      // ... the host's Throw for it has come
        // what was drawn; where the guess had the ball last frame and how fast it was going there; the correction
        // still gliding (drawn = guess + err)
        Vec3 shown[kMaxPlayers], target[kMaxPlayers], tvel[kMaxPlayers], err[kMaxPlayers];
        bool valid[kMaxPlayers] = {};
        float snapNow = -1;         // the host's game clock when it sent the latest snapshot (-1: a host before 0.3.15)
        bool held = false;          // my grab or catch, in my hand here until the snapshots show it
        int heldHand = -1;
        float heldAt = 0, prevTrig[2] = {0, 0};
        float relT[2] = {-1, -1};   // (THE CLASSIC THROW: my trigger's release, its launch classicSpinHalf on)
        int holds = -1;                 // (... the hand my ball is drawn in: HandState::heldT as it takes it)
        bool blk[kMaxPlayers] = {};   // my block of that ball, flying on here until the snapshots show the host's
        Ball blkBall[kMaxPlayers];    // ... just after it
        float blkAt[kMaxPlayers] = {}, blkReal[kMaxPlayers] = {};   // ... its time as drawn (my clock less the lead's part), and when seen
        // FIREBALL BLITZ (0.3.24): the same for each fireball, by its owner and slot. My throw's fireball (mineBall) is
        // drawn in the slot the host will put it in (the first free one: mineSlot)
        Vec3 fireShown[kMaxPlayers][kMaxFire], fireTarget[kMaxPlayers][kMaxFire], fireTvel[kMaxPlayers][kMaxFire],
             fireErr[kMaxPlayers][kMaxFire];
        bool fireValid[kMaxPlayers][kMaxFire] = {};
        bool fireBlk[kMaxPlayers][kMaxFire] = {};
        Ball fireBlkBall[kMaxPlayers][kMaxFire];
        float fireBlkAt[kMaxPlayers][kMaxFire] = {}, fireBlkReal[kMaxPlayers][kMaxFire] = {};
        int mineSlot = -1;
        // each ball's flight, from the snapshots (which don't say): since when on the host's clock, its last metre of
        // headway, and whether its owner's throw has yet to cross their foul line (Game::knowFlights)
        struct Flight { int kind = 0; bool pending = false; float since = 0, progX = 0, progZ = 0, progT = 0; } flight[kMaxPlayers];
        bool fireKnown = false;   // the latest snapshot had the fireballs' spin and bounces and the host's clock (0.3.24)
    } ahead;

    // helpers exposed for rendering / tests
    Pose handPose(int p, int h) const;   // a hand as the rules have it (a bot's: PlayerState::botPhysQ)
    Vec3 launcherPoint(int p, int h) const;
    // where throws leave hand h, in its grip space: the launcher; CLASSIC's, where it holds the ball (THE CLASSIC HOLD)
    Vec3 launcherLocal(int h) const { return tun.classicThrowNow() ? holdLocal(h) : tun.launcherOffset; }
    // where a ball held in hand h sits, in its grip space (THE BALL IN THE LEFT PALM: holdOffset, mirrored for the left)
    Vec3 holdLocal(int h) const {
        if (tun.classicThrowNow()) {   // (THE CLASSIC HOLD: before its shield, the left hand's mirrored)
            Vec3 o = tun.classicHoldOffset;
            if (h == 0) o.x = -o.x;
            return o;
        }
        Vec3 o = tun.holdOffset;
        if (h == 0 && tun.palmHoldNow()) o.x = -o.x;
        return o;
    }
    Vec3 catcherPoint(int p, int h) const;
    Vec3 knucklePoint(int p, int h) const;
    Pose shieldPose(int p, int h) const;
    float fistGap(int p0, int h0, int p1, int h1) const;   // closest distance between two fists (segments), metres
    // the arena to play in: the classic court's collision (kept for switching back) or the EXPERIMENTAL one; sets the
    // foul line and the out-of-arena box with it
    void useArena(int kind, const std::vector<CollisionTri>& classic);   // ARENA_*
    int arenaKind = -1;   // the collision in use: ARENA_* (-1: set some other way, e.g. tests' setArena)
    int arenaGutter = 0;  // ... and THE GUTTER in it (0.3.27): tun.gutterNow() when it was made, 0 none
    Vec3 meetRing(int p) const;           // the centre of p's ring at the meeting point
    bool inMeetRing(int p, int h) const;  // that fist's knuckles are inside p's ring
    bool meetLit(int p, int h) const;     // ... and closed: its ring lights up (offered)
    float meetLitT[2] = {-1, -1};         // host: since when each player has had a fist lit in its ring (-1: not)
    Pose shieldLocal(int h) const;           // plate pose in grip space (plate normal = local +Y)
    bool noBodies = false;   // (AIM OFF WALLS: SHARP's tries, on their copy of the game: no ball hits a player)
    Vec3 strikeZoneCenter(int p) const;
    // every ball crossing a strike zone's plane, counted or not, for the log (main.cpp writes and clears them each frame;
    // a player's report, 2026-11-26: "just hit one that definitely didn't count"): whose ball, whose zone, how far from
    // its middle, the reach that counts, the ball's state (BallState: 3 flying, 5 returning) and whether it counted
    struct ZoneCross { int ball, victim, state; float dist, reach, scale; Vec3 at; bool counted; };
    std::vector<ZoneCross> zoneCrosses;
    Vec3 peakAngVel(int p, int h, float now) const;
    Vec3 classicSpin(int p, int h, float releaseT) const;   // (THE CLASSIC THROW: Tunables::classicSpinHalf)
    Vec3 recentHandVel(int p, int h, const Vec3& localPoint, float now) const;   // velocity of a grip-local point
    Pose knucklePose(int p, int h) const;
    Vec3 idlePoint(int p) const { return tun.spawner[p] + Vec3{0, tun.spawnerIdleHeight, 0}; }
    // a ball you can take off the spawner: resting on it, or already up and rising to it (owner, 2026-11-10: a hand
    // went through the rising ball; it used to wait for the top, 0.9 s of a ball in plain sight)
    bool grabbable(const Ball& b) const {
        return b.state == BallState::Idle || (b.state == BallState::Spawning && b.timer <= tun.spawnRiseTime);
    }
    // within hand h's reach to grab or catch (its catcher's, and round the fist when that plays), r the reach (m)
    Vec3 fistPoint(int p, int h) const { return pl[p].in.hand[h].grip.transform(tun.fistReachOffset); }
    bool inReach(int p, int h, const Vec3& pos, float r) const {
        return length(catcherPoint(p, h) - pos) < r || (tun.fistReachNow() && length(fistPoint(p, h) - pos) < r);
    }
    // THE PICKUP (0.3.29, Tunables::pickupClose): where a ball held in hand h sits (its palm), and how near it a ball
    // comes off the spawner
    Vec3 palmPoint(int p, int h) const { return handPose(p, h).transform(holdLocal(h)); }
    float pickupReach(int p) const { return (tun.pickupClose + ballRadius(p)) * (pl[p].onHands ? tun.handsReach : 1.f); }
    // a person's hand h takes p's ball off the spawner (a bot reaches for it its own way): a trigger press at the ball,
    // or a swing through it with the trigger already held; from 0.3.29, either only near the palm (the old way with an
    // older version in the match)
    bool pickupInReach(int p, int h, const Vec3& pos, bool pressed, float trigger) const {
        // (THE CLASSIC THROW, 0.3.33: the original's catcher, its capsule's reach round the point 22 cm ahead, which takes in
        //  the hand as well; the held ball's place at the launcher, 25 cm ahead, had put the pickup out past the hand:
        //  the owner on MOJO, 2026-12-22, "I was having a hard time grabbing the ball")
        if (tun.classicThrowNow() && !pl[p].in.hand[h].bare) return trigger > 0.5f && inReach(p, h, pos, catchReach(p));
        if (tun.pickupCloseNow()) return trigger > 0.5f && length(palmPoint(p, h) - pos) < pickupReach(p);
        return (pressed && length(launcherPoint(p, h) - pos) < 0.25f * (pl[p].onHands ? tun.handsReach : 1.f)) ||
               (trigger > 0.5f && inReach(p, h, pos, catchReach(p)));
    }
    // p's own ball could be taken by hand h now, the trigger pulled (the game shows p it is in reach)
    bool ballInReach(int p, int h) const {
        const Ball& b = pl[p].ball;
        if (!pl[p].in.hand[h].tracked || b.state == BallState::Held || b.scored) return false;
        if (!grabbable(b) && b.state != BallState::Flying && b.state != BallState::Returning) return false;
        if (grabbable(b) && tun.classicThrowNow() && !pl[p].in.hand[h].bare) return inReach(p, h, b.pos, catchReach(p));   // (CLASSIC, 0.3.33)
        if (grabbable(b) && tun.pickupCloseNow()) return length(palmPoint(p, h) - b.pos) < pickupReach(p);   // (0.3.29)
        return inReach(p, h, b.pos, tun.catchHalfHeight + ballRadius(p));
    }
    // CATCHES ONLINE (a player's report, 2026-11-10: returns hard to catch in someone else's room, not every time). A
    // player who isn't hosting sees the balls one round trip late (the snapshot's way here, their hand's way back), so a
    // ball they snatch as it reaches their hand has already gone on past it here. Their catch is also judged against
    // the ball where it was then: seenLate[p], that round trip (s, set by the host each frame; 0: the host, bots,
    // offline), within lateCatchSlack either way and never more than lateCatchMax back. Only catches; nothing else.
    float seenLate[kMaxPlayers] = {};
    bool lateCatch = true;   // (tests and the lag test: off to compare)
    static constexpr float lateCatchSlack = 0.04f, lateCatchMax = 0.25f;
    struct BallTrack { static constexpr int kN = 40; Vec3 p[kN]; float t[kN] = {}; int n = 0, head = 0; } track[kMaxPlayers];
    bool sawBallNear(int p, const Vec3& at, float reach) const;   // p's own ball, as p saw it, came within reach of `at`
    // BLOCKS ONLINE (a player's report, 2026-11-11: "a shield held low didn't deflect; always got hit"; measured 11-14,
    // tools/run_shield_test.py: a block made 0.15 s before the ball arrived failed past a ~230 ms round trip, 0.08 s
    // before past ~110 ms). A ball that would hit a player who isn't hosting, while they have a shield or knuckle guard
    // up, waits where it touched them for their round trip (seenLate, at most lateBlockMax): their hands as they arrive
    // meanwhile are judged against the ball where it was when they saw it. A block there deflects it from that point;
    // none, and the hit counts as before. The host, bots and offline play are as they were.
    bool lateBlock = true;   // (tests and the lag test: off to compare)
    static constexpr float lateBlockMax = 0.25f;
    // what it decided, for the session log (main.cpp): late blocks counted, waits that ended in a hit, and the last
    // one's player, kind (0 shield, 1 knuckle guard, 2 a hit) and round trip (s)
    int lateBlocks = 0, lateWaitHits = 0, lateLastPlayer = -1, lateLastKind = -1;
    float lateLastRtt = 0;   // (as catches: the ball pauses where it touched them for at most this long)
    bool tryBlock(Ball& b, int ball, int q, int hh, int pass, const Vec3& from, const Vec3& to, float r);   // q's hand hh: shield (pass 0) or knuckle guard (pass 1)
    Vec3 chestPoint(int p) const;
    float throwSpeedFromHandSpeed(float handSpeed, int thrower) const;
    // a guard's bounce (n: its face, toward the ball; surfaceVel: its motion; punch: a knuckle guard's), before a punch's
    // aim and the speed cap (deflectMoving); public for tests (KNUCKLE RETURNS)
    Vec3 deflectVelocity(Ball& b, const Vec3& n, const Vec3& surfaceVel, bool punch, float contactRadius) const;
    // public for tests; ball: whose ball did it; by: who earns it (four players: their ball grows)
    void addStrike(int againstPlayer, const Vec3& where, int ball = -1, int by = -1);
    Vec3 handVelocity(int p, int h, float now) const;
    float catchReach(int p) const;
    float ballRadius(int p) const { return pl[p].ball.juggling ? tun.juggleRadius : tun.projectileRadius * pl[p].ball.scale; }
    float strikeScale(int strikes) const;
    // a ball that raises its shield when held: charged, or any ball with SHIELDS: ALWAYS ON (MAIDEN)
    bool shieldCharged(const Ball& b) const { return b.charged || tun.maidenNow(); }
    // the flight of `owner`'s ball from now (up to `horizon` seconds, in steps of dt: the game's own, so it matches the
    // real flight step for step) as the game would play it if nothing of player `reader` touched it (its body and hands
    // out of the way); stops when the ball stops flying or someone else deflects it. A copy of the game runs it: a few
    // times a throw, not every frame.
    // (RETURNS: HOMING, 0.3.32: a return homes on its owner's chest, and the copy has the reader out of the way; so a
    // return to the reader homes on `chest`, where the reader's chest will be, as it settles where it watches: the
    // bot's r.body. Without it, where the reader's chest is now)
    void predictBall(int owner, int reader, float horizon, float dt, std::vector<BallPathPt>& out, const Vec3* chest = nullptr) const;
    // (predictBall's copy: the player whose returns home on homeChest, not on their chest as the copy has it; -1 none)
    int homeFor = -1;
    Vec3 homeChest{};
    // (the owner, 2026-12-17: "the homing should be towards the head not the chest")
    Vec3 homingPoint(int p) const { return pl[p].in.head.p; }
    Vec3 homingTarget(int p) const { return p == homeFor ? homeChest : homingPoint(p); }
    // (a return's aim as it starts: everyone's, the bots' too; they go for the catch of their own ball every time,
    // botWatch, so how often it gets them is their reach, hands and read, as a person's)
    // where p's return off the far wall at `from` is aimed: HOMING the head; CLASSIC's STRAIGHT the reference's spot (the
    // research, 2026-12-21: the ball's place across the court, sideways over +-2.5 m and its height about 2 m over +-2 m,
    // mirrored onto a 65 cm disc 1.35 m up on the centre line at the owner's depth: off the ceiling it comes back low,
    // off one side to the other); an older game's STRAIGHT the chest. DIAMOND: in the rolled court's own axes, as the
    // reference builds it in its court's space (the research, 2026-12-21): the classic court's cross-section about its
    // centre (2 m up) is DIAMOND's end about kRollCY, turned 45 degrees (exparena::diamondEnd). FOUR CORNERS: about each
    // player's own line to the centre, across the way they face (corners 2 and 3 face along z: aimed about x's line
    // theirs flew past them through the middle; the 0.3.33 review, 2026-12-26)
    // KNUCKLE RETURNS: CLASSIC: ball `owner`'s ball off q's guard (knuckle) or shield, n its plane, vs the hand's speed
    void classicDeflect(Ball& b, int owner, int q, bool knuckle, const Vec3& n, const Vec3& vs, const Vec3& from);
    Vec3 returnAim(int p, const Vec3& from) const {
        if (tun.returnsHomingNow()) return homingTarget(p);
        if (!tun.returnsClassicNow()) return chestPoint(p);
        const bool rolled = arenaKind == ARENA_DIAMOND;
        const float c = 0.70710678f, cy = rolled ? exparena::kRollCY : 2.f;
        const bool cornerZ = !rolled && std::fabs(facing(p).z) > 0.5f;   // (across the court is x for them)
        const float across = cornerZ ? from.x : from.z;
        const float lz = rolled ? c * ((from.y - cy) + from.z) : across, ly = rolled ? c * ((from.y - cy) - from.z) : from.y - cy;
        float sx = clampf(lz / 2.5f, -1.f, 1.f), sy = clampf(ly / 2.f, -1.f, 1.f);
        const float r = std::sqrt(sx * sx + sy * sy);
        if (r > 1.f) { sx /= r; sy /= r; }
        // (the disc's centre stays 1.35 m over the platform on the centre line, in front of the player as on the classic
        // court; only the mirrored offset is turned with the rolled walls: the reference has no DIAMOND, and its own
        // centre turned with the court would sit low off to one side)
        const float tz = -0.65f * sx, ty = -0.65f * sy;
        if (cornerZ) return {tz, 1.35f + ty, pl[p].in.head.p.z};
        if (!rolled) return {pl[p].in.head.p.x, 1.35f + ty, tz};
        return {pl[p].in.head.p.x, 1.35f + c * (tz + ty), c * (tz - ty)};
    }
    // the bot's body: where its shoulder is and where a grip puts its wrist (within tun.botArm of the shoulder), and
    // whether a ball of radius r at pos would touch a body whose head is at `head` (as hitsBody)
    Vec3 botShoulder(int p, int h) const;
    Quat botFacing(int p) const;   // the way a bot faces, as its rules have it (its head's turn, but for its glances)
    Quat botCatchQ(int p, int h, const Vec3& at, const Vec3& ballVel) const;   // a catching hand's turn, its arm natural
    Quat botFacingAt(int p, float turn) const;   // its rules' facing turned by `turn` about up (PIVOT AND REACH), no bow
    // AIR GUITAR's guitar (0.3.26; the owner, 2026-11-24: "manifest an actual guitar"): while bot p plays its win, where
    // its hologram guitar is for the head and hands drawn (`in`): the guitar's own frame (the middle of its body at the
    // origin, the neck along +X, its face -Z) into the world; show: 0 .. 1 as it comes to its hands. False: no guitar.
    // Drawn only. Guests and spectators: PlayerState::botProp comes in the host's snapshot (its last byte)
    bool botGuitar(int p, const PlayerInput& in, Mat4& place, float& show) const;
    // THE ROPE (0.3.27; the owner, 2026-11-27, a bot's jump-rope win: "copy our big circles"; "the rope on the floor,
    // could it bend and make subtle sparks as it hits it naturally"): while bot p turns its rope, the rope for the head
    // and hands drawn (`in`): kRopePts points from the end of its left hand's handle to its right's, laid along the
    // floor where it reaches it; floor: how far past the floor the rope would have gone (m; 0: clear of it), at
    // `touch` (the middle of the part on the floor), sliding along `slide`; show 0 .. 1 as it comes to its hands. False:
    // no rope. Drawn only (the bot's hands and jump are its own, sent as ever); guests: PlayerState::botRope
    static constexpr int kRopePts = 65;
    bool botRopeShape(int p, const PlayerInput& in, Vec3* pts, float& floor, Vec3& touch, Vec3& slide, float& show) const;
    Vec3 botWrist(int h, const Pose& grip) const;
    Vec3 botInReach(int p, int h, const Pose& grip) const;   // the grip's position, moved in if the arm can't reach it
    Pose botTuck(int p, int h, const Vec3& head) const;       // hand h pulled in to its side (a shield out of the way)
    bool bodyTouches(const Vec3& head, const Vec3& pos, float r) const;
    bool hitsBody(int victim, const Vec3& pos, float r) const;
    static bool classicBodyTouches(const Pose& head, const Vec3& pos, float r);
    static Pose facingMiddle(const Vec3& head);   // (a head known only by its place: level, toward the other end)
    bool bodyTouchesPath(const Vec3& head, const Vec3& from, const Vec3& to, float r) const;   // anywhere from `from` to `to`
    float now = 0;

    void startCountdown();   // round 1 of a new match: the 3-2-1
private:
    void stepMatch(float dt);
    void endRound(int winner);   // Advanced: a round won (by points, at time, or in sudden death)
    float lastFistLog = 0;
public:
    bool meetLog = false;       // a meeting diagnostic is ready (main.cpp logs it): closest fist gap, triggers
    float meetGap = 0, meetTrig[2] = {0, 0};
private:
    void stepPlayer(int p, float dt);
    void recordHand(int p, int h);   // the hand's pose into its history (throw speed, spin, a shield's swing)
    void stepBall(int p, float dt, int ignoredPlayer = -1);   // (ignoredPlayer: a bot's read of a ball, it can't be hit)
    void planBankAim(Ball& b, const Vec3& from, float radius) const;   // BANK ASSIST: at a bounce, the turn of the leg after
    void stepBot(int p, float dt);
    void toFire(int p);                         // FIREBALL BLITZ: p's thrown ball becomes a fireball; its tee refills (or waits)
    void stepFire(int p, int k, float dt);
    int fireSub(Ball& b, float h, Vec3& at) const;   // ... one step of its flight (the room's walls); bounces in it
    void fizzle(int p, int k, bool show = true);
    void knockOut(int q, int by, const Vec3& at);
    Vec3 botFireAim(int p, int h, const BotSkill& sk, Vec3& spin);
    bool botFireDodge(int p, const BotSkill& sk, const Vec3& right, Vec3& bodyWant);
    void botWatch(int p, int k, const BotSkill& sk);     // keeps botRead[k] up to date and plans the answer
    void botWatchAs(int p, int k, const BotSkill& sk);   // (botWatch with the skill it reads this ball with)
    void botHomingCatch(int p, const BotSkill& sk);             // (RETURNS: HOMING: its hand meets its own return)
    void botPlan(int p, int k, const BotSkill& sk);
    bool botReachable(int p, int h, const Pose& grip, float by) const;   // in reach, and the hand gets there by game time `by`
    // a plan for read k (BOT_*: hand h at `grip`, its body at `body`, hand `tuck` pulled in) tried on a copy of the game
    // while `owner`'s ball flies: the copy's own stepBot carries it out (botFrozen: no new reads or plans there), so it
    // moves exactly as the bot will. 2 nothing comes of it, 1 a strike against it (a block into its own foul zone, or
    // its strike zone), 0 it is hit; -1 not known yet (no tryouts left this step)
    int botTry(int p, int k, int owner, int plan, int h, const Pose& grip, const Vec3& body, int tuck, float turn = 0) const;
    bool botFrozen = false;
    std::vector<GameEvent> served_;   // throws served since the last step
    float lastDt = 1.f / 72;    // the last step's length (the bot's reads run in the same steps)
    // the bot's tryouts left this step (six at most: the rest of a plan waits for the next step), and whether a plan
    // wanted more
    static constexpr int kBotTriesPerStep = 6;
    mutable int botTriesLeft = 0;
    mutable bool botTriesOut = false;
    void botPlanShot(int p, const BotSkill& sk, int hand = -1);   // tries one more throw (planned shots; hand: from that one)
    void botChooseIntent(int p, const BotSkill& sk);           // BotSkill::hunts: what its next throw is for
    // BOT STYLES (a player's report, 2026-11-17: "probably need different logic for basic and advanced bots"; the owner:
    // a bot option with its level, Tunables::botPlay, not tied to the match): a BRAWLER holds the ball 35% shorter, and the
    // better levels punch through a ball they block with a knuckle guard; a DUELLIST keeps its shield while you keep
    // yours (its shield the only guard, as before), and the hunting levels throw at you at once when you have no shield,
    // and aim at you more. In the two-player rooms (the SQUARE, DIAMOND); the four-player rooms' bots as they were
    bool twoPlayerRoom() const { return np == 2 && !octagon(); }   // (the SQUARE, DIAMOND)
    bool brawler() const { return tun.botPlay == 0 && twoPlayerRoom(); }
    bool duelist() const { return tun.botPlay == 1 && twoPlayerRoom(); }
    float botHoldTime(const BotSkill& sk);                     // seconds it holds a ball it just took (one draw)
    Vec3 botHuntAim(int p, int style, int j, Vec3& spin, float aimError = 0.f);   // ... and where it aims a throw of that shape (j: which way)
    BotSkill botSkillOf(int p) const;
    Pose botBlockGrip(int p, int h, int plan, const BallPathPt& at) const;   // the grip that puts the shield / guard / catcher on the ball
    void launch(int p, int h, Vec3 dir, float speed, Vec3 spin, bool assist = true);
    void spawnBall(int p);
    void riseAfterHit(Ball& b);   // (a ball that hit someone: home up from the floor, 0.3.33)
    void deflect(Ball& b, const Vec3& n, int deflector, float assistDeg, const Vec3& from);
public:   // (BALL MARKS ask it which surface a bounce was on)
    bool sweepArena(const Vec3& from, const Vec3& to, float r, Vec3& hitPos, Vec3& hitN, uint32_t& tags) const;
private:
    bool hitsShield(int p, int h, const Vec3& from, const Vec3& to, float r, Vec3& n) const;
    bool hitsBox(const Pose& box, const Vec3& half, const Vec3& from, const Vec3& to, float r, Vec3& n,
                 float* entry = nullptr) const;   // (entry: how far along from -> to it met the box)
    // (contactRadius > 0: WALL GRIP, the guard grips the ball where it meets it)
    void deflectMoving(Ball& b, const Vec3& n, const Vec3& surfaceVel, int deflector, float assistDeg, const Vec3& from,
                       bool punch = false, float contactRadius = 0.f);
    bool gripsNow() const { return tun.wallGripNow(); }   // (BOUNCES: WALL GRIP; its rooms: Tunables::bouncesNow)
    void scorePoint(int scorer, int victim, const Vec3& where, int ball);
    int botThreat(int p) const;   // four players: whose ball read 0 watches (the most urgent attack); two: the other
    int botAim(int p) const { return np == 2 ? 1 - p : pl[p].botTarget >= 0 ? pl[p].botTarget : aimTarget(p, pl[p].in.head.p, facing(p)); }
    int botPickTarget(int p);     // four players: a rival to throw at (random)
    void emit(EventType t, int p, int h, const Vec3& pos, float v = 0, int ball = -1) {
        events.push_back({t, p, h, pos, v, ball});
    }
    float rnd();
    uint32_t rng = 0x12345u;
};
