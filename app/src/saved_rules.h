#pragma once
// A room's options as numbers: MY SAVES' slots, a slot sent to someone (send_settings.h), a replay's rules; and what
// settings.cfg writes where an older game looks. In a header of its own from 2026-12-26, so the tests read them too.
#include "game.h"
#include <algorithm>
#include <cmath>
#include <vector>

// MY SAVES: a slot holds the room's options as numbers, in this order (older games skip the line)
constexpr size_t kSaveFields = 23;
// (a slot's own bot settings from 0.3.32, at kSaveBot on, three of them, MY SAVES' alone: never a room's rules. A slot
// saved before THE CLASSIC BALL ends with them (30 numbers), so the rules added after it go after them, from
// kSaveClassic on, and are read only when there (an older slot: the standard ones). saveOfRules leaves the bot's three
// at kSaveNoBot, none: a room's rules, a replay's or a sent slot carry no bot settings, and MY SAVES puts them in)
constexpr size_t kSaveBot = 27, kSaveClassic = 30;
constexpr int kSaveNoBot = -1;
// STRIKE ZONE: CLASSIC and KNUCKLE RETURNS: CLASSIC (0.3.33) in the places an older game reads, a slot's and
// settings.cfg's: REGULATION. An older game holds a number it doesn't know to the most it has, so CLASSIC's 3 and 4 read
// there as LARGE (90 cm) and MAX EFFORT, chosen by nobody (the 0.3.33 review, 2026-12-26); each has a number of its own
// after the others. (3 and 4 are still read there: 0.3.33's own test builds wrote them)
inline int olderZone(const Tunables& t) { return t.strikeZone >= 3 ? 1 : t.strikeZone; }
inline int olderReturns(const Tunables& t) { return t.knuckleReturns >= 4 ? 0 : t.knuckleReturns; }
inline std::vector<int> saveOfRules(const Tunables& t) {
    // (STRIKES: RETURNS ONLY and BALL GROWTH: CLASSIC, 0.3.32, are their own numbers after the bot's, and their old
    // places hold REGULATION, so an older game reading the slot plays the regulation rule, not FASTER)
    const bool returnsOnly = t.strikeSpeed >= 3, classicGrowth = t.ballGrowth >= 4;
    // (0.3.33: THROW POWER: CLASSIC and STRIKES: THROWS AND RETURNS after the CLASSIC returns' number; their old places
    // REGULATION and RETURNS ONLY (an older game: the nearest it has))
    const bool classicThrow = t.throwPower == 4, strikesBoth = t.strikeSpeed >= 4;
    return {t.advanced, t.shields, t.knuckleMode, (int)std::lround(t.basicMatchTime), (int)std::lround(t.advancedRoundTime), t.health,
            t.fireBalls, t.teamMode, t.oneTurns, returnsOnly ? 0 : t.strikeSpeed, t.foulShift, t.maiden, t.aimAssist, olderZone(t),
            classicGrowth ? 3 : t.ballGrowth,
            t.advancedRoundsToWin, t.shieldSize, t.ballFeel & BALL_FEEL_ALL, t.wallsLively, t.wallGrip, t.bankAssist, classicThrow ? 0 : t.throwPower,
            olderReturns(t), t.gutter, t.wallsClassic, t.curveAssist, t.aimOffWalls,   // (0.3.27: THE GUTTER the 24th, CLASSIC,
                                                                                       // CURVE ASSIST, AIM OFF WALLS; older slots have 23)
            kSaveNoBot, kSaveNoBot, kSaveNoBot,                                        // (the bot's: MY SAVES' own, kSaveBot)
            classicGrowth, returnsOnly, 0,   // (third: STRAIGHT returns as chosen 2026-12-17 to 12-19, no longer read: 0)
            t.returnsHoming ? 0 : 1,         // (fourth: STRAIGHT, THE EFFORT CARD's CLASSIC, 2026-12-21; THE CLASSIC BALL, 0.3.32: kSaveClassic)
            classicThrow, strikesBoth,       // (0.3.33: THE CLASSIC THROW)
            t.aimSharp,                      // (0.3.33: AIM OFF WALLS: SHARP)
            t.strikeZone >= 3, t.knuckleReturns >= 4};   // (0.3.33: STRIKE ZONE: CLASSIC, KNUCKLE RETURNS: CLASSIC)
}
inline Tunables rulesOfSave(const Tunables& room, const std::vector<int>& v) {
    Tunables t = room;
    if (v.size() < kSaveFields) return t;
    t.advanced = v[0] != 0; t.shields = v[1] != 0; t.knuckleMode = std::max(-1, std::min(1, v[2]));
    t.basicMatchTime = (float)std::max(0, std::min(3600, v[3])); t.advancedRoundTime = (float)std::max(0, std::min(3600, v[4]));
    t.health = std::max(1, std::min(10, v[5])); t.fireBalls = std::max(1, std::min(4, v[6])); t.teamMode = std::max(0, std::min(2, v[7]));
    t.oneTurns = v[8] != 0; t.strikeSpeed = std::max(0, std::min(2, v[9])); t.foulShift = std::max(-2, std::min(2, v[10]));
    t.maiden = v[11] != 0; t.aimAssist = std::max(-1, std::min(3, v[12])); t.strikeZone = std::max(0, std::min(3, v[13]));
    t.ballGrowth = std::max(0, std::min(3, v[14])); t.advancedRoundsToWin = std::max(1, std::min(5, v[15]));
    t.shieldSize = std::max(0, std::min(4, v[16])); t.ballFeel = v[17] & BALL_FEEL_ALL; t.wallsLively = v[18] != 0; t.wallGrip = v[19] != 0;
    t.bankAssist = std::max(0, std::min(3, v[20])); t.throwPower = std::max(0, std::min(3, v[21])); t.knuckleReturns = std::max(0, std::min(4, v[22]));
    t.gutter = v.size() > 23 ? std::max(0, std::min(3, v[23])) : Tunables().gutter;   // (THE GUTTER, 0.3.27; older slots: the standard)
    t.wallsClassic = v.size() > 24 && v[24] != 0; t.curveAssist = v.size() > 25 && v[25] != 0;   // (CLASSIC, CURVE ASSIST)
    t.aimOffWalls = v.size() > 26 && v[26] != 0;   // (AIM OFF WALLS)
    // (THE CLASSIC BALL, 0.3.32, after the bot's three: a slot without them plays the regulation ones and HOMING)
    if (v.size() > kSaveClassic && v[kSaveClassic] != 0) t.ballGrowth = 4;
    if (v.size() > kSaveClassic + 1 && v[kSaveClassic + 1] != 0) t.strikeSpeed = 3;
    // (a slot's STRAIGHT from 2026-12-17 to 12-19, kSaveClassic + 2, no longer chosen: passed over; CLASSIC's, 2026-12-21, the next)
    t.returnsHoming = !(v.size() > kSaveClassic + 3 && v[kSaveClassic + 3] != 0);
    if (v.size() > kSaveClassic + 4 && v[kSaveClassic + 4] != 0) t.throwPower = 4;    // (THE CLASSIC THROW, 0.3.33)
    if (v.size() > kSaveClassic + 5 && v[kSaveClassic + 5] != 0) t.strikeSpeed = 4;
    t.aimSharp = v.size() > kSaveClassic + 6 && v[kSaveClassic + 6] != 0;   // (0.3.33)
    if (v.size() > kSaveClassic + 7 && v[kSaveClassic + 7] != 0) t.strikeZone = 3;       // (STRIKE ZONE: CLASSIC)
    if (v.size() > kSaveClassic + 8 && v[kSaveClassic + 8] != 0) t.knuckleReturns = 4;   // (KNUCKLE RETURNS: CLASSIC)
    return t;
}
