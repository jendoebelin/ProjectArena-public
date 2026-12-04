# Tuning the practice bot from real play

The practice bot's levels (`app/src/game.cpp`, `kBotSkills`; what each number means: `BotSkill` in `game.h`) set how
fast it reacts, how fast its hands and body move, how hard it throws and how often it does something about a ball.
They started as estimates; recordings of real matches show what real players do, so the levels can match them.

## 1. Record

On the headset (or PC), in developer mode (a file named `dev_mode` in the game's folder; from 0.3.28 the button is
hidden without it): **MENU → MY STATS → RECORD MY MATCHES: ON**. Every match you play is then saved, from the
3-2-1 to the end, in the game's folder: `recordings/match_YYYYMMDD_HHMMSS.par` (about 5 MB for 3 minutes; the newest
20 are kept). Only your own movement is kept (with a bot opponent, its movement too); `app/src/record.h` has the
file's layout. A tester who wants to help sends their files by hand (the privacy policy says how they are used).

Practice against the bot at a set level, against MATCH MY LEVEL, and online matches all record the same way.

## 2. Copy them off

Quest (from the repository folder, with the headset connected):

```
adb pull /sdcard/Android/data/com.projectarena.game/files/recordings recordings_quest
```

PC: `%APPDATA%\ProjectArena\recordings`.

## 3. Analyze

```
python -I tools/analyze_play.py recordings_quest
python -I tools/analyze_play.py recordings_quest --json player.json
```

It reads every recording in the folder and prints, for the person who recorded them:

- **THROWS**: speed (and the top tenth), the hand's top speed in the swing, how many were curved or off a wall;
- **DEFENDING**: of the balls that came at them, how many they took on the shield, punched, dodged or were hit by,
  and their **reaction**: how soon after the throw their head or a hand starts to move (median, and their quickest
  quarter);
- **MOVING**: how fast their hands and head move (the top 5%), how far they reach, lean and duck; catches;
- **their level from their results** against the bot: each match, the bot's level moved up or down by how the
  points went (winning by as many as were scored is two levels up), weighted by the points played. This is the guide
  to trust: a skilled player often moves little (the owner's first recordings: a level of 2.6 from results, but
  ROOKIE by speed alone);
- the level their **speeds alone** are nearest, and their numbers as a `BotSkill` row (reaction, defend, handSpeed,
  bodySpeed, throwHand) to compare with or put in the table.

Recordings keep the raw match, so a better analyzer can be run again on old recordings: nobody has to play again.

## 4. Tune

Gather recordings from several players of different skill, line their rows up, and set the levels to match: for
example PRO as the middle player, CHAMPION as the best. The limits every level keeps (reach, a person's top speeds)
are in `Tunables` (`botArm`, `botBodyRange`, ...) and should stay within what the fastest real player shows. After a
change, `tools/run_tests.bat`: the bot's tests check it still moves within those limits, that UNBEATABLE is not hit,
and that MATCH MY LEVEL evens the points out.

## MATCH MY LEVEL

The other way the bot meets real players: on the practice MATCH OPTIONS page, **MATCH MY LEVEL** lets the level
follow the player (`Tunables::botAdapt`, `botMatch`): up 0.15 of a level each time the player scores against it, down
each time it scores, between ROOKIE and UNBEATABLE, blending the levels' numbers in between (`botSkillAt`). It settles
where both score about as often. The level is kept in `settings.cfg` (`botmatch`).

## The shapes of its throws (0.3.28)

SPEKKIOCT, 2026-12-01: the bots "do not hit the walls and do curve shots as often or frequently as humans do"; the
owner: "way less frequency on the straight shots". At a person, each level throws this share of its balls curved or
off a side wall (`BotSkill::shaped`): ROOKIE and AMATEUR 70 %, PRO and ALL-STAR 80 %, CHAMPION and UNBEATABLE 85 %
(theirs from their own shapes' table, `botChooseIntent`: a tenth straight for a strike, under a sixth at you). A bank
is aimed at the player's mirror in the wall and a curve out to the side, spun to bend back in; neither goes through
AIM ASSIST, which had turned the lower levels' banks back into straight throws (before, none of their curves or banks
scored). Bots throwing at bots throw as before, so matches of bots alone score as they did.

Measured with `PA_SHAPE_MEASURE=4 build/tests/test_game.exe app/assets_open/arena.col` (each level at a bot of its own
level and at a player standing still, 4 seeds x 2 minutes). Straight throws at a player standing still, before and
after: ROOKIE 32 % -> 25 %, AMATEUR 47 % -> 33 %, PRO 32 % -> 22 %, ALL-STAR 100 % -> 21 %, CHAMPION and UNBEATABLE
about 43 % -> 24 %. Points on that player in 8 minutes: ROOKIE 25 -> 37, AMATEUR 43 -> 46, PRO 34 -> 53 (their banks
now land), ALL-STAR 154 -> 108 (banks take longer and give strikes too), CHAMPION 51 -> 52, UNBEATABLE 56 -> 60.

Then the owner, the same day, after playing it: "i did see more banks and walls but i want more, ceiling lobs or floor
bounces too". At a person each ball also has its shape (`botPrefKind`: off a wall 35 %, curved 35 %, off the floor
15 %, a lob off the ceiling 15 %): the lower levels throw it, ALL-STAR's tries favour it (then any other shape, then
straight), and the hunting levels' table has lobs (`HUNT_CEILING`, aimed at the player's mirror in the classic court's
ceiling, 4 m up) and the floor as often as a curved bank. When the hunting levels' chosen shape finds no way through,
they try a bank, a curve, the floor and a lob before a straight throw (the owner's match that day: 4 of the room
bot's 18 throws curved, the rest straight; 15 of the 18 landed, 9 strikes and 6 hits). At a player standing still,
over 4 seeds x 2 minutes: ALL-STAR 32 straight, 42 off a wall, 30 off the floor, 28 off the ceiling, 6 curved; PRO 19
straight, 41 off a wall, 36 curved, 12 off the ceiling, 5 off the floor (a throw is counted under each way it went).
Bots at bots: as before, no lobs.
