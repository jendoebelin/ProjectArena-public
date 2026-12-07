// EFFORT (0.3.29): what the player's own body did, estimated on the headset from its tracking. Calories, how far and
// how fast the arms swung, the power that went into each throw, ducks, dodges, steps, and which parts of the body did
// the work (a heat map on a figure: MY STATS > EFFORT).
// The owner, 2026-12-05: "the real effort stats not just the speed of the ball but the power that went into it comes
// from a real person ... these will only be collected in headset locally and not saved to the server." Kept in
// effort.cfg beside settings.cfg; nothing here is sent anywhere. The body's size comes from the player's standing
// height, read from the headset while they play ("Estimate from height"): no weight is asked for or stored.
// The model (estimates, not measurements):
//  - mass from height: stature = standing eye height / 0.936, mass = 23 * stature^2 (a BMI of 23)
//  - the arms: each one's kinetic energy against the body (the arm's effective mass at the hand, 1.5% of the body,
//    plus the controller) and its potential energy (2% of the body, plus the controller, rising with the hand). Rising
//    energy is work the muscles did (25% efficient: 4 J of food a joule); falling energy, braking (eccentric, 120%)
//  - holding an arm out: 1.5 W a newton metre the shoulder holds
//  - the body: its centre of mass rising and falling (60% of the neck's travel) and its starts and stops (75% of the
//    body moving), with the same efficiencies; stepping across the floor, 2.5 J a kilogram a metre
//  - standing and playing costs 1.3 METs (1 MET = 1 kcal a kilogram an hour); ACTIVE is what's above 1 MET
//  - tracking jitter never counts: a rise or fall counts once it has turned back by more than jitter
// It reads the room's own space (tracking space), so the court's moves (keeping the centre, blinks) aren't the player's.
#pragma once
#include <string>

#include "math3d.h"

namespace effort {

// the parts of the body the work is credited to (the figure's regions). ARM_L / ARM_R: the player's own left and right
enum Region : int { ARM_L, ARM_R, SHOULDERS, CHEST, BACK, CORE, LEGS, kRegions };
const char* regionName(int r);   // "LEFT ARM", "RIGHT ARM", "SHOULDERS", "CHEST", "BACK", "CORE", "LEGS"
// each region's share of the body's muscle (how hard a part worked: its work over its share)
float regionMuscleShare(int r);

// one span's totals: LAST MATCH, TODAY, ALL TIME
struct Totals {
    double seconds = 0;           // time played: a match or lesson in progress, the player in it
    double kgHours = 0;           // the body's mass times the hours played (METs = kcal / kgHours)
    double kcal = 0;              // energy used while playing, standing included (kcal)
    double activeKcal = 0;        // ... above resting (1 MET)
    double armPath[2] = {0, 0};   // how far each hand travelled against the body (m; 0 left, 1 right)
    double armWork = 0;           // the arms' positive mechanical work (J)
    double moved = 0;             // how far the body travelled across the floor (m)
    double region[kRegions] = {}; // the energy each part of the body used (J of food; standing not included)
    float fastestHand = 0;        // the fastest a hand moved (m/s, through the room)
    float bestThrowW = 0;         // the strongest throw: the arm's power while it sped the hand up (W)
    float bestThrowJ = 0;         // the most energy an arm put into a throw (J)
    float deepestDuck = 0;        // how far below standing the head went (m)
    int throws = 0, ducks = 0, dodges = 0, matches = 0;

    void add(const Totals& o);    // sums; the records: the larger
    float mets() const { return kgHours > 1e-9 ? float(kcal / kgHours) : 0.f; }   // average intensity
    double regionTotal() const;
    // how hard each part worked for its size, 0..1 (the hardest: 1); all 0 with too little work to show
    void heat(float out[kRegions]) const;
};

// one frame of the player, in the room's own (tracking) space, y up from the floor
struct Frame {
    Pose head;                    // the eyes
    bool headOk = false;
    Pose hand[2];                 // the grips (controllers) or palms (hands)
    bool handOk[2] = {false, false};
    bool controller[2] = {true, true};   // each hand holding a controller: its weight is moved too (a bare hand: none)
    bool threat = false;          // a rival's ball is flying at the player (a quick move now is a dodge)
};

class Tracker {
public:
    Totals last, today, all;      // LAST MATCH (or lesson), TODAY, ALL TIME
    int day = 0;                  // TODAY's date (YYYYMMDD, the headset's own)
    float eyeHeight = 1.62f;      // the standing eye height in use (m): the last match's, until this one's is known

    // the body this estimate assumes
    float stature() const;        // m, from eyeHeight
    float massKg() const;

    void setDay(int yyyymmdd);    // a new date starts TODAY afresh
    void beginMatch();            // a match or lesson starts: LAST MATCH afresh, the height read again
    void endMatch(bool countMatch); // it ended (countMatch: a match, not a lesson: MATCHES counts it)
    void step(const Frame& f, float dt);   // a frame of play
    void pause();                 // not playing for a while (the next frame starts the filters afresh)
    void onThrow(int hand);       // the player threw with this hand (the game's Throw event)

    // live, for an in-match display: METs over about the last half minute
    float liveMets() const;

    bool save(const std::string& path) const;   // effort.cfg
    bool load(const std::string& path);         // (missing or unreadable: false, the totals left as they were)
    std::string serialize() const;
    bool parse(const std::string& text);
    void clearAll();              // ERASE: every span and the height

    // a quantity's rises and falls, each counted once it has turned back by more than eps (jitter never counts), the
    // parts of the body weighed frame by frame as it went (w[0]: rising, w[1]: falling)
    struct Swing {
        bool on = false;
        int dir = 0;              // +1 rising, -1 falling, 0 not moving yet
        double ext = 0, from = 0, last = 0;
        double w[2][kRegions] = {};
    };

private:
    template <class F> void each(F f) { f(last); f(today); f(all); }
    void addEnergy(double joules, const float share[kRegions]);
    void updateHeight();
    bool heightKnown() const { return heightTime_ >= 3.f; }

    // the body
    bool have_ = false;
    Vec3 neckF_, neckPrev_, neckVel_, anchor_;
    Vec3 fwd_{0, 0, -1};
    Swing vert_;                  // the neck's height
    double bodyKE_ = 0;
    bool ducking_ = false;
    float threatT_ = 0;           // a rival's ball coming (seconds left of the window)
    bool dodged_ = false;         // ... and its dodge counted
    // the arms
    bool handHave_[2] = {false, false};
    Vec3 handRelF_[2], handRelPrev_[2], handRelVel_[2], pathAnchor_[2];
    Vec3 handF_[2], handPrev_[2], handVel_[2];
    Swing arm_[2];                // each arm's energy
    // the throws: each hand's kinetic energy through the room, recently
    struct KeSample { double t; float ke; };
    static constexpr int kKe = 160;
    KeSample keHist_[2][kKe];
    int keN_[2] = {0, 0}, keHead_[2] = {0, 0};
    double clock_ = 0;            // seconds played since start-up (the samples' times)
    // the height: time spent at each eye height this match (1 cm bins from 0.90 m)
    static constexpr int kBins = 140;
    float heightBins_[kBins] = {};
    float heightTime_ = 0, heightCheck_ = 0;
    // live METs: the energy rate, smoothed over about 30 s (W)
    double liveW_ = 0;
    double frameJ_ = 0;
};

}   // namespace effort
