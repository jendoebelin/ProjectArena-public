# Project Arena privacy policy

_Last updated: 29 December 2026. Contact: vrsportsfan@gmail.com._

Project Arena is a free, open-source VR game. This policy explains what the game and the community servers do with
information about you.

**Who is responsible for your data:** Jennifer Doebelin, United States, who runs Project Arena and its official
server under the studio name CrossGenGaming. Contact: vrsportsfan@gmail.com.

**Where it is kept:** the official server is in a data centre in the United States (Oracle Cloud), and its daily
encrypted backups are on the server operator's computer, also in the United States. What the game sends the server is
stored and processed there, wherever you play from.

## What stays on your device

The game keeps these in its own folder on your headset or PC (`%APPDATA%\ProjectArena` on PC):
- your player name;
- your avatar choices (from version 0.3.24 also up to three saved looks, and how often you chose each country, so
  your countries come first in the list);
- the players you muted (from version 0.3.24: their names, and the server's code for each; see Player reports);
- your settings and camera positions;
- a diagnostic log;
- a private random player key (made once; it is what your statistics are kept under, below);
- MATCH MY LEVEL's level for the practice bot (one number);
- your TRAINING bests (from version 0.3.12: each lesson's best time and accuracy, which lessons you passed);
- your match recordings, only if you turn them on (below);
- from version 0.3.28, only if you use them: the match you just played (REPLAYS), the matches you save
  (MY REPLAYS), and with each clip you save, the part of the match it shows (see Replays, clips and score cards);
- from version 0.3.29, your EFFORT totals (see EFFORT, below);
- a random id for cross-play rooms (from version 0.3.33; sent only when you join one, see Cross-play rooms).

They are not sent to us, except in a bug report you choose to send (below). Uninstalling the game removes them on
Quest; on PC you can delete the folder.

## Passthrough and your room (Quest, only when you turn it on)

SETTINGS > PASSTHROUGH shows your room around the court through the headset's cameras. The camera images go from
the headset's system straight to the display; the game never receives them, and nothing is recorded or sent.
In the WINDOW mode on Quest 3 / 3S the game asks for access to **spatial data**: the headset's depth map of your
room, used frame by frame on the headset to hide real things inside the court. It is not stored or sent anywhere,
and you can refuse it (WINDOW then works without hiding them).

## Hand tracking round the controller (Quest from version 0.3.28, PC from 0.3.33)

When you hold the controllers, the game asks the headset's **hand tracking** where your fingers are on them, so
your own hands in the game sit on the controller as yours really do. It is used frame by frame on the headset to draw
your own hands, and nothing else: it is not stored, not kept in replays or clips, and not sent anywhere. Other
players see your hands posed from your trigger and grip buttons only. If the headset doesn't sense your fingers
(hand tracking turned off, or controllers that don't report it), your hands are posed from the buttons instead.

Your game does tell the match which kind of controllers you hold (a Quest 2's, a Valve Index's), so other players see
yours in your hands. It goes with your movements, a match's replay keeps it with them, and it is used only to draw them.

## Playing with your bare hands (Quest from version 0.3.29, PC from 0.3.33)

When you put the controllers down, the game uses the headset's **hand tracking** so your hands can play. On the
headset, each frame, it turns where your hand's joints are into what a controller would give: where your palm is,
which way it faces, and whether your hand is closed (or pinched). Only that is used in play. It is sent to the other
players and kept in replays and clips the same way a controller's position and trigger are, with a mark that the hand
is bare so nobody draws a controller in it. With it goes which RELEASE setting the hand uses, so the host's game
measures its throws as yours would; that isn't kept. The joints themselves (your fingers) are used on the headset to
draw your own hands and, on PUSH TO TALK, to see when one finger is held out so your mic opens (POINT TO TALK), and
nothing else: they are not stored, not kept in replays or clips, and not sent anywhere. Other players see your hands
posed from open or closed only. On a PC your headset's software and SteamVR (or Meta's PC app) pass your hands'
joints to the game on that PC, and the game does the same with them there. SETTINGS > CONTROLLERS > HANDS: OFF keeps your hands out of matches; the menus still
work by pointing and pinching.

The game also has a throw log for testing, which only a developer can turn on, for their own headset. In the game's
diagnostic log on that headset it notes each throw's hand speed, turning and path around the release, which way it
went against the player it was thrown at and how open the hand was; and, when POINT TO TALK opens or closes the mic
(or nearly does), how straight the fingers read. It is off in the game as it ships.

## EFFORT (from version 0.3.29)

- MY STATS → EFFORT estimates what your body did while you played.
- It's worked out on your device from how the headset and controllers move and the height it reads. It never asks
  your weight.
- Only the totals are kept: last match, today and all time, and from version 0.3.30 all time by the effort level
  each match was played at.
- They're never sent: not to our server, not in replays, clips or score cards, not in a bug report.
- They're estimates, not medical measurements. ERASE MY EFFORT clears them.

## Replays, clips and score cards (from version 0.3.28, only when you use them)

**REPLAYS** (MULTIPLAYER > REPLAYS) is off unless you turn it on. When it is on, your headset keeps the match you just
played in a hosted room: how every player in it moved (head and hands), their names and avatar looks, the balls and
the game's events (throws, hits, blocks, points), so you can watch it again on your own headset. It is erased when
your next match starts, 5 minutes after the match ended, or when you leave the room or turn REPLAYS off. With
**RECORD MY BOT PLAY** on, matches with a bot are kept too (practice included, never TRAINING). A replay never has
anyone's voice, and never camera or room images.

**MY REPLAYS:** SAVE THIS MATCH keeps that match in the game's folder on your headset until you delete it. Up to 5
are kept; a new one takes the place of the oldest one you haven't starred.

**Clips:** SAVE CLIP TO HEADSET makes a video of up to 30 seconds of a replay, with the game's own sounds (never voice
or music), and puts it in your headset's gallery (on a PC, your Videos folder). With it the game keeps, in its own
folder, the part of the match the clip shows, so MY REPLAYS can play it again; deleting the clip in MY REPLAYS removes
both. **SAVE SCORE CARD** puts a picture of the last match's result in the gallery (on a PC, your Pictures folder):
the players' names, the score, each player's match statistics, and the date and time. What you do with a clip or a
score card afterwards is up to you; the game doesn't send them anywhere.

**Other players' replays of you.** Each player in your hosted-room match who has REPLAYS on keeps the match on their
own headset in the same way, and can save it and make clips of it: your movement, your avatar's look and your name,
never your voice. Their clips and score cards show the players' names, as the game does.

Nothing of replays, clips or score cards is sent to our server, and replays never leave the headset on their own.
Uninstalling the game removes its folder (the kept and saved matches); clips and score cards in the gallery stay
until you delete them there.

## Match recordings (a developer option, off for players)

Match recording is a tool for tuning the practice bot. From version 0.3.28 it is not in the game's menus and does not
record unless the game is in developer mode (on our own test devices); before 0.3.28 it was **MENU → MY STATS →
RECORD MY MATCHES**, off unless you turned it on, and if you had turned it on it now records no more. When it records,
the game saves each match, frame by frame, in its folder on the device: how **your own** head and hands moved, the
balls, and the game's events (throws, hits, blocks, points). Another person's movement is never saved, only their
ball; with the practice bot, its movement is saved too (it is not a person). The newest 20 recordings are kept and
older ones are deleted. Recordings made before 0.3.28 stay in the game's folder until you uninstall the game.
(REPLAYS, above, are a separate feature.)

Recordings never leave your device on their own. You can choose to send one to us (for example by email to
vrsportsfan@gmail.com) to help make the practice bot play more like real people; we use it only for that and delete
it when you ask. How someone moves can be personal, so send one only if you are comfortable with that.

## Bug reports (only when you send one)

**MENU → REPORT BUG** sends the official server a report with:
- the category and note you chose;
- your player name, the time, the game version and headset model;
- your network, room and match state, your avatar choices and settings;
- the game's recent diagnostic log (gameplay and connection events; no voice, no camera or room images);
- the internet address it came from (to stop report spam).

Reports are used only to find and fix problems, are kept on the official server for up to 12 months, and are not
shared with anyone else. If a report cannot be sent, it waits on your device and is sent the next time the game
starts.

## Player reports (only when you send one)

**MENU → REPORT PLAYER** (in a room, or at an arena while spectating) sends the official server:
- the name of the player you report, the reason and note you chose;
- your player name;
- the names of the other people in that room;
- the same details as a bug report (above).

The server adds the internet address the reported player is connected from, so a ban can be applied. Only the people
who run the official server see reports and addresses; the reported player is not told who reported them. Reports
are used to keep the game safe (warnings and bans) and are kept for up to 12 months. Banned addresses and names are
kept on the server while the ban lasts.

**MUTE** on the same page silences one player's voice for you only. Until version 0.3.22 it lasted until you quit
the game. From version 0.3.24 the game keeps it on your device (that player's name, and the community server's code
for them when there is one), so they stay muted whenever you meet them again, until you unmute them (SETTINGS >
VOICE AND MUTES > MUTED PLAYERS). The code is worked out by the server, when your game asks, from your private
player key and theirs (as the salted hashes the server keeps, below): the same person keeps the same code when they
change their name, every player who asks gets a different code for them, and it says nothing about anyone's key.
It gives a code only for someone you are playing or watching with: to know that, it remembers, in memory while you
are connected, whose games yours exchanged game packets with in the last 10 minutes.
The server keeps nothing of it, and nothing about who you muted is sent.

## What other players see

When you play online or on your local network, other players in the same arena receive:
- your player name and avatar look;
- your head and hand positions;
- game events;
- from version 0.3.30, only when you press SEND (MY SAVES, or SEND MY SETTINGS in a room): the match settings you
  chose, sent through the room's host to the other players in your room (never to spectators). Each of them decides
  whether to save them in one of their own MY SAVES slots; nothing is kept unless they do. The community server only
  passes them on and keeps nothing of them.

They can also hear your **voice** while you talk, if voice chat is on and you are in a room with them:
- push-to-talk is the default;
- open mic is optional;
- you can mute spectators, other players or everyone.

Voice is streamed live and is **never recorded or stored** by the game or by the community server. The headset asks
for microphone permission the first time you press TALK in a room (from version 0.3.30 a panel shows TALK's button the
first time you are in a room with someone; NO THANKS puts it away); you can refuse it and still play.

## Cross-play rooms (only when you turn them on and join one)

From version 0.3.33, **MULTIPLAYER > CROSS-PLAY ROOMS** (off unless you turn it on) lists rooms run by the communities of
other games. When you join one, our server passes these on to the server that community runs:
- your player name, with _PA after it;
- a random id your game makes once and keeps, so that community can tell it is the same player next time (it is not
  your player key, and it says nothing about your device);
- your avatar's look;
- your head and hand movement, and what you do in the match (throws, hits, blocks).

Everyone in that room receives your name, look and movement. The server is run by the community, not by us: what it or
its players keep, and for how long, is outside our control. Because the id stays the same, they can recognize you even
after you change your name. Your voice, your private player key, your real device name and your internet address are not
passed on. Nothing is passed on while you are not in such a room.

**What our server keeps:** its log notes your player name, game version, which room you joined, and when you joined and
left. When our practice bot is in the room, it also keeps a technical record of the match (throws, catches, blocks, ball
positions, scores and results) with no names, player ids or looks. We use it to fix problems and improve the bot. It is
deleted after 7 days. These matches do not count in your statistics.

The id is made on your device. Uninstalling the game (or deleting its folder on PC) removes it, and a reinstalled game
makes a new one.

## Player statistics (online matches against another player)

When you play an online match against another person (never the practice bot), the official server keeps your career
statistics: matches, wins, throws and throws on target, hits, blocks and balls faced, catches, your top throw speed,
the player name you used, and when you were first and last seen. From version 0.3.8 the same numbers are also kept
for each kind of match (standard rules, HOTDOG matches without shields, and other custom match options), next to the
overall total. From version 0.3.30 the kinds include THE EFFORT CARD's levels: LESSER (the standard rules as they were
up to 0.3.29, so the standard matches kept before then count as LESSER), STANDARD and HARDER.
From version 0.3.9 the server also keeps how many of your hits came from balls you blocked or punched back (FROM
RETURNS); those no longer count toward your throw accuracy.
- They are kept under your game's private player key. The server stores only a scrambled form of that key (a salted
  hash), never the key itself, and no IP address, real name or account.
- They are **public in the game**: other players and spectators see them on the screen over the court and in the
  streaming view, and you see your own in **MENU → MY STATS**. The game tells you this once, the first time you
  enter an online arena room.
- A match counts only when both players' games report the same result.
- The first-seen and last-seen times are used to spot abuse (for example spam, or the same player connected from two
  places at once).
- **MENU → MY STATS → DELETE MY STATS** erases them from the server at any time. Uninstalling the game (or deleting
  its folder on PC) makes a new player key, so a reinstalled game starts new statistics; ask
  vrsportsfan@gmail.com to remove old ones.
- **MENU → MY STATS → MOVE MY STATS** (from version 0.3.32) gives another headset or a reinstalled game your
  statistics: GET A CODE asks the server for a six-letter code, which you type into the other game within 10
  minutes. While the code lasts the server holds it and your player key in memory only (never written anywhere), so
  it can hand the key to the game that types the code; the code works once. That game keeps its own old key aside on
  the headset. Nothing new is collected.
- Statistics are kept until you delete them, or for 24 months after you were last seen.

## TRAINING leaderboards (from version 0.3.12)

When you pass a TRAINING lesson, your game sends your best time and best accuracy for that lesson to the official
server (and sends your bests again when it connects, so results from offline play arrive later). The server keeps,
for each lesson you passed: your best time, your best accuracy (how many of how many), the player name you use now
(from version 0.3.32 it follows your renames), and when it was last improved.
- They are kept under the same scrambled form of your player key as your statistics; no IP address, real name or
  account.
- They are **public in the game**: the leaderboards show the top ten names and results, and your own place.
- **MENU → MY STATS → DELETE MY STATS** erases them together with your statistics. They are also removed 24 months
  after your last improvement.
- Results that can't be real for a lesson (too fast, more throws than it has) are refused and noted in the server's log
  with the player name. A new training best is noted there too: the player name, the lesson and the result.

## SOUND STUDIO votes (from version 0.3.16)

When you vote UP or DOWN on a sound in the SOUND STUDIO, your game sends the vote to the official server, which keeps,
for each sound you voted on: your vote and when you last changed it.
- They are kept under the same scrambled form of your player key as your statistics; no name, IP address or account.
- **Not public**: you only ever see your own votes. The server's operator sees each sound's totals (how many up, how
  many down), which may be posted on Discord when a sound leaves the library; never who voted.
- Taking a vote back deletes it. **MENU → MY STATS → DELETE MY STATS** erases all of them with your statistics. They
  are also removed 24 months after you last changed them.
- To show the studio's sounds, your game downloads them from the server into its own folder; nothing from your
  headset is sent for that except your scrambled key, so the server can tell you your own votes.

## The Crowd (live matches on the web, from version 0.3.7)

When you host an **online** arena, the official server shows your match on The Crowd, a public web page
(crowd.aftersparc.com) where anyone can follow live matches and cheer:
- what it shows: the host's player name, the players' names (the two in the tank; from version 0.3.24 all four in
  FOUR CORNERS and FIREBALL BLITZ), their countries (COUNTRY FLAG) or colours, the score (FIREBALL BLITZ: each
  player's health), this match's statistics, the rules and the clock, and in a one-on-one match the two players'
  career statistics (public in the game already);
- it is **live only**: nothing about the match is stored for the page, and a match leaves the page when its arena
  closes;
- fans who turned on The Crowd's **notifications** (below) may get one on their phone or computer when you host an
  online arena, or when a match you play in starts: it names the host, or the players and the mode. Fans can't pick a
  player to follow, and nothing about you is kept on the server for it; the notification stays on the fan's device
  like any other until they clear it;
- the same live information (the host's and the players' names, the room and its rules) is also shown in the
  #live-arenas channel of the community Discord server, which Discord keeps until it is deleted: ours is one status
  message the server edits in place (it always shows only who is playing now), and a short alert when someone starts
  hosting, which the server deletes as soon as that arena closes;
- the fans' cheers, waved flags and how many fans watch come back to the arena (flags, the lights at the ends, the
  screen over the court). They are counts only: nobody in the arena sees who the fans are.

**Fans on The Crowd** use it anonymously: no sign-in, no name, no account. The server keeps a fan's connection in
memory only while the page is open, and uses the phone's IP address only to limit how many connections one address
can open (and how many devices one address can turn notifications on for in a day); it is not written to any log or
file. The web server keeps no access log. The fan score ("call it") is
kept on the phone only. The page sets no cookies and uses no analytics or advertising.

**Notifications on The Crowd (only when you turn them on).** The bell at the top of the page lets a fan get a
notification on their phone or computer when people are playing: when someone hosts an arena or a match starts, or
only when a match starts. There is no following a particular player. When you turn it on, your browser makes an
anonymous push address for this device (a web address at your browser maker's push service, such as Google, Apple,
Mozilla or Microsoft, with two keys), and the official server keeps it with your choices: what to be told about, how
often at most, your quiet hours (on to start, 10 PM to 8 AM) and your time zone offset (so quiet hours work), when it
last notified you, when you last opened the page, and whether the push service has refused it lately. Nothing else:
no name, account, email or phone number, and no IP address. The notification's text is encrypted so the push service
can't read it; it says who is hosting or playing. It is deleted when you turn notifications off (the bell, or **Turn
off notifications**), when the push service says the address is no longer used (or refuses it three times in a
row), or a year after you last opened The Crowd. It is not in the server's backups (only the server's own signing key
is; your page registers your device again when you open it). Your choices are also kept on your phone (browser
storage).

## Community servers

A community server forwards game and voice packets between players. It sees your IP address, as any internet
service does, and does not show it to other players. The official server keeps a short log of when a player name
joins and leaves, with the game's version number (from 0.3.11), to keep the service running, to see who needs an
update and to deal with abuse. It does not store voice or movement.
What it keeps about matches is under Player statistics and Cross-play rooms.
Community servers run by other people follow their own rules.

## Discord status (PC, from version 0.3.13)

On a PC with the Discord app running, the game tells Discord what you are doing so it can show "Playing Project
Arena" (or "Project Arena - Spectator") in your profile: playing, watching or in the lobby, the rules, how long, and
the room's size. It goes straight to the Discord app on your PC, never through our servers, and Discord shows it as
its own settings say (User Settings > Activity Privacy). To turn it off in the game: SETTINGS > GRAPHICS AND VIEW >
DISCORD STATUS (or the Spectator Controls window). The Quest version does not do this.

## Your webcam (PC spectator view, only when you turn on SELFIE)

The PC spectator view can show your webcam in a corner of its picture, for streaming. The game reads the camera on your
PC and draws it into the picture on your screen; it never saves it, and never sends it anywhere (what you stream is
up to you and your streaming software). It is off until you press C or the Selfie button, and the camera is released
when you turn it off.

## The store's ownership check (Meta Quest store version, from version 0.3.17)

When the version from the Meta Horizon Store starts, it asks Meta's software on your headset whether your account
owns the game, as every store game must. The game only learns yes or no; it asks Meta for nothing else about you
(no user ID, name or friends) and sends nothing about it to our server. Meta handles the check under its own privacy
policy. The GitHub, SideQuest and PC versions don't do this check.

## Updates (from version 0.3.13)

UPDATE NOW on PC downloads the new version straight from the game's GitHub release page (github.com), as your browser
would; on Quest it opens the store page or the GitHub page in the headset's browser. Nothing about you is sent with it.

## What we do not do

- No accounts (statistics are tied to a random key, not to you).
- No advertising.
- No analytics or advertising tracking (the statistics above are game results shown in the game).
- No selling or sharing of personal information.
- The game does not use your Meta account data beyond what the Meta Horizon Store itself provides.

## How we protect it

- Players never see each other's internet addresses; the server forwards packets only between connected games.
- Statistics are kept under a scrambled form of your game's player key (a salted hash), never the key itself, and
  only the server's own account can read the table. A match counts only when both players' games agree on it.
- From 20 November 2026 the server's data (statistics, leaderboards, SOUND STUDIO votes, reports) is copied once a
  day to the server operator's own computer, encrypted so only the operator's account there can open it, so it can
  be restored if the server fails. The newest 14 copies are kept, so something you delete is gone from the copies
  within 14 days. So that restoring a copy can't bring back statistics you deleted, the server keeps a note that a
  deletion happened (only its time and the scrambled form of your key: no name, nothing else) for 30 days, and applies
  it again whenever it starts. What you earn after deleting is kept.
- Voice, passthrough images and the finger joints from hand tracking are never stored.
- Data travels unencrypted between the game and the server (like most small game servers). It holds nothing secret:
  your player name and game statistics are public in the game anyway, and there are no passwords, emails or payments.
- The full technical list (what, where, who, how long) is `docs/DATA_AND_SECURITY.md` in the game's open-source
  repository.

## Your choices

- Delete your statistics any time: **MENU → MY STATS → DELETE MY STATS**.
- REPLAYS is off unless you turn it on (**MULTIPLAYER > REPLAYS**).
- Clear your EFFORT totals any time: **MENU → MY STATS → EFFORT → ERASE MY EFFORT**.
- Match recordings are a developer option, off for players (before 0.3.28: **MENU → MY STATS → RECORD MY MATCHES**),
  and stay on your device.
- Ask us to delete anything else we hold about you (reports naming you, old statistics from a game you reinstalled):
  email vrsportsfan@gmail.com with your player name. We answer within 30 days.
- Play offline or on your home network (**MULTIPLAYER → ONLINE: OFF**): then nothing reaches our server.

## Children

The game is not directed at children under 13 (or the minimum age in your country).

## Changes

Changes to this policy are published on this page with a new date.
