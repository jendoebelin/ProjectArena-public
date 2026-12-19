# Running an Project Arena community server

The community server is one small Python program, `server/projectarena_relay.py` (MIT, no dependencies). It works like
a shared LAN for everyone connected to it: players see each other's hosted games in the menu, join, and spectate,
exactly as on home Wi-Fi. Players never see each other's IP addresses; the server only forwards game packets.

## What you need
- Any machine with Python 3.8+ and a public IP: a small VPS (1 CPU, 512 MB RAM is plenty) or a home PC with a
  forwarded port.
- UDP port **47780** open to the internet.
- Bandwidth: about 90 packets/s each way per player (~40 KB/s per player in a match).

## How many players one server carries (measured 2026-11-09)

`tools/relay_load_test.py` feeds the relay's own code the packets the game sends (rooms of two, rooms of four, people
waiting, spectators in the lobby, someone talking) and measures the CPU it needs. On one ARM Neoverse-N1 core with
Python 3.12, outbound traffic included:

| Players online | Everyone in rooms: CPU, outbound | 20 % of them in the lobby: CPU, outbound |
|---|---|---|
| 50 | 4 %, 15 Mbit/s | 10 %, 38 Mbit/s |
| 100 | 10 %, 33 Mbit/s | 35 %, 134 Mbit/s |
| 150 | 18 %, 54 Mbit/s | 75 %, 288 Mbit/s |
| 200 (the default `--max-clients`) | 27 %, 80 Mbit/s | 128 % (too much), 494 Mbit/s |

- **The lobby is what grows fastest.** A spectator in the lobby watches every arena, so each one receives every
  host's snapshots (30 a second) and room updates (15 a second): the traffic grows with players times arenas.
- **About 50 lobby spectators are the limit today** whatever the CPU: past that, each host's sending exceeds its rate
  limit (`HOST_RATE`, 2500 packets a second) and the relay drops some of its packets, its own players' too.
- **Bandwidth before CPU:** check the machine's network limit and the provider's monthly allowance (Oracle's free tier:
  10 TB a month outbound, about 31 Mbit/s if used around the clock).
- What-if (`--lobby-state 5 --lobby-room 2`): if hosts sent lobby spectators 5 snapshots and 2 room updates a second,
  100 players with 20 % in the lobby would need about 45 Mbit/s instead of 134, and the drops at 60 lobby spectators
  go away.

Run it on a server without copying anything, at the lowest priority:

    ssh USER@SERVER "nice -n 19 python3 -I - --relay /path/to/projectarena_relay.py --udp" < tools/relay_load_test.py

## Usage watch (2026-12-16)

The relay keeps its own daily figures, so a rush of players is seen before the table above runs out. Per UTC day:
the peak players online, in rooms (hosting or playing) and in the lobby (spectating every arena: the costly place),
how many different players joined, and the bytes it sent. They are kept in `usage.json` beside `--stats` (60 days;
counts only: today's names as salted hashes, dropped at midnight), and each day ends with a journal line:

    usage 2026-12-16: peak 7 online (5 in rooms, 2 in the lobby), 19 players, 1.2 GB out; month so far 14 GB, pace 410.0 GB of 10 TB

The pace is the month's bytes so far / the days elapsed * the month's days, against Oracle's free 10 TB. The levels
(constants `USAGE_WATCH` and `USAGE_ACT` at the top of the usage watch in the relay, easy to change):
- **WATCH**: 3 days in a row with 50+ online, or 25+ in the lobby, or a pace of 6+ TB.
- **ACT**: 2 days in a row with 100+ online, or 40+ in the lobby, or a pace of 8.5+ TB; or 180+ online on any day (at
  once, the same evening: near `--max-clients` 200).

With `--server-alerts FILE` (a file holding a Discord webhook's address, as `--match-alerts`; on the official server
the owner's private #server-alerts, written by `python -I tools/deploy_relay.py server-alerts`) the relay posts one
message when the level changes (WATCH, ACT, down again, back to normal), never daily: the level, the measure, the
last days' figures and the first steps from docs/CONTINGENCY.md, "A rush of players". Counts only: never a player's
name or an address. Without the file the figures are only logged. To read them: `journalctl -u projectarena-relay |
grep "usage "`.

## Quick start

    python3 server/projectarena_relay.py --port 47780 --stats player_stats.db

Self-tests (run a local copy and fake players): `python3 server/test_relay.py`, `python3 server/test_relay_stats.py`,
`python3 server/test_relay_moderation.py`.

## Run it as a service (Linux, systemd)

    sudo useradd --system --no-create-home projectarena
    sudo cp server/projectarena_relay.py /opt/projectarena_relay.py
    sudo install -d -m 700 -o projectarena -g projectarena /opt/projectarena   # its statistics (private)
    sudo tee /etc/systemd/system/projectarena-relay.service >/dev/null <<'UNIT'
    [Unit]
    Description=Project Arena community relay
    After=network-online.target
    [Service]
    User=projectarena
    ExecStart=/usr/bin/python3 /opt/projectarena_relay.py --port 47780 --max-clients 200 --stats /opt/projectarena/player_stats.db
    Restart=always
    [Install]
    WantedBy=multi-user.target
    UNIT
    sudo systemctl enable --now projectarena-relay
    sudo ufw allow 47780/udp        # if you use ufw

Give players the address, e.g. `play.yourdomain.net:47780` (a DNS name is easier to type than an IP).

## How players connect
In the headset: **MENU → SETTINGS → SERVER**, type the address on the keyboard, **DONE**. Then **MENU →
ONLINE: OFF (LAN)** switches to **ONLINE: ON**; games hosted on the server appear in the list. **HOST GAME**, joining
and **SPECTATE GAMES** work as on a LAN. Switch back to LAN play with the same button.

## Safety and limits
- Each player gets a random session token bound to their address; forged or foreign packets are dropped.
- Only game packets (max 1200 bytes) are forwarded; each player is rate-limited (1000 packets/s).
- Players on a different game version do not see each other's games (no confusing half-working matches).
- Names are limited to A-Z, 0-9, space, '-' and '.'. The server logs only joins and leaves (no packet contents).
- `--max-clients` caps load. There are no accounts; matches are host-authoritative, so a modified host could cheat.
  Voice is forwarded live inside a room and never stored.

## Player statistics (from 0.3.6)

With `--stats FILE` the server keeps each player's career (matches, wins, throws and throws on target, hits, blocks,
balls faced, catches, top speed) in a SQLite file, and the game shows them on the screen over the court, in the PC
spectator's VS screen and in MENU > MY STATS.
- The game sends a private random key once per connection; the server stores only HMAC-SHA256(salt, key). The salt
  is `FILE.salt`, made by the server; the table and the salt are made readable by the server's account only.
- The host reports a finished match between two people; it counts only when the other player's game confirms the
  same winner and score within 60 s. Impossible numbers are refused; one result per host every 30 s.
- Players can delete their own row (MY STATS > DELETE MY STATS); rows unseen for 24 months are removed at start and
  once a day. One key connected from two places is logged.
- Back up the table and the salt together, encrypted (`docs/SERVER_SETUP.md`). If you run a public server, publish a
  privacy policy that says this (the official one: `docs/PRIVACY.md`).
- The full data list and the known gaps: `docs/DATA_AND_SECURITY.md`.

## Reports and moderation
- **REPORT BUG** and **REPORT PLAYER** in the game send text reports over TCP to the same port; they are saved in
  `--reports` (player reports as `player_report_*.txt`). A player report names the reported player, the reason, the
  reporter's note, everyone who was in the room and the game's recent log; the server adds the address the reported
  name is connected from, which only you (the operator) see.
- **Bans:** `--bans bans.txt` (one per line: an IP address, or `name:PLAYERNAME`; `#` starts a comment). The file is
  re-read within a few seconds of a change: banned players are disconnected and see BANNED when they try again.
- **Blocked names:** names with slurs or hate words are never shown to other players (they see PLAYER), including a
  rename while online; `word:WORD` lines in the bans file add words (found anywhere in a name, at least 3 letters).
- Players can also mute one person for themselves (REPORT PLAYER > MUTE) or whole groups (SETTINGS > VOICE AND MUTES).
  From 0.3.24 a mute is kept on the player's headset; the relay's MUTECODE gives their game a code for each person
  (from both players' key hashes, different for each asker, worked out on request and never stored; only for someone
  the asker has exchanged game packets with, or shares a host with, in the last 10 minutes), so a mute
  holds when the muted player renames. An older relay doesn't answer it: the game then keeps the mute by name.
