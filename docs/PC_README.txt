Project Arena for PC VR (SteamVR, Meta Quest Link / Air Link, Windows Mixed Reality, Virtual Desktop)
==========================================================================================

What you need
  - Windows 10 or 11, 64-bit
  - A graphics card with OpenGL 4.3 (GeForce GTX 900 / Radeon RX 400 or newer)
  - A PC VR headset with motion controllers: Valve Index, HTC Vive, Windows Mixed Reality, or a Meta Quest over
    Quest Link / Air Link / Virtual Desktop
  - An OpenXR runtime set as active: SteamVR (Settings > OpenXR > Set SteamVR as OpenXR runtime) or the Meta
    Quest Link app. Project Arena uses whichever is active.
  - Internet for online play; a clear play space of about 2 x 2 m

Install
  1. Unzip this folder anywhere (for example Documents\ProjectArena). Keep the "assets" folder beside the exe.
  2. Start SteamVR (or Quest Link) and put the headset on.
  3. Double-click ProjectArena.exe. A window on the desktop shows what the headset sees.
  To update, unzip the new version over this one (your settings are kept in %APPDATA%\ProjectArena).

Play together
  - Online (the default): MENU > MULTIPLAYER shows the rooms on the community server; Quest and PC players meet
    there. HOST A ROOM to open one, or JOIN someone's; in the waiting area press JOIN QUEUE (the red button) to play.
  - Same home network instead: MULTIPLAYER > ONLINE: OFF (LAN), then host and join the same way.
  - You start in the lobby over the practice court, with the main menu in front of you: point at a button, or at
    the court to play the bot, and pull the trigger.
  - Two players start face to face in the centre: hold your trigger and bump fists (or wait 10 seconds).
  - Hold the left grip to talk. MENU > REPORT BUG sends us a note and the game's recent log; MENU > REPORT PLAYER
    reports or mutes someone in your room.

Controls
  Trigger        hold near your ball to grab it; swing and let go to throw
  Charged ball   holding one raises your shield; your fists punch balls away
  Menu           Quest and Rift (Touch): hold Y, on the left controller.  Index: left B.  Vive / WMR: left menu button.
                 PS VR2: hold Triangle.  Steam Frame: hold the left D-pad.  Bare hands: left palm to you, thumb on the
                 middle fingertip, hold.
  Re-centre      Index: right B.  Vive / WMR: right menu button.  Quest: B.  Or click a thumbstick.
  Left grip      push to talk

If the game does not start, open %APPDATA%\ProjectArena\projectarena_log.txt (it says what went wrong).
If your PC has two graphics cards and the headset stays on "Waiting" while the window on the desktop shows the game, the
two are on different cards. The game says so when it can tell. To fix it: Windows Settings > System > Display >
Graphics, add ProjectArena.exe, choose the headset's card, then restart SteamVR (or Link) and the game.
Clips you save from a replay (REPLAYS > MY REPLAYS) are in your Videos folder, Videos\Project Arena; score cards in
Pictures\Project Arena.

Quest players can play standalone too: see README-Quest.txt on the release page.
Project Arena is free and open source (MIT; art CC BY 4.0): https://github.com/jendoebelin/ProjectArena-public
Questions: vrsportsfan@gmail.com


Watching without a headset (spectator / streaming)
--------------------------------------------------
  Run ProjectArena.exe with no headset connected (or with --spectate) and it opens a spectator window instead: it
  connects to the community server, finds a live match by itself and shows it with player names and the score.
  If you wanted to play and see NO HEADSET FOUND: close it, connect the headset, start SteamVR or Link, open it again.
  A "Spectator Controls" window opens beside it with a button for everything below (F1 shows / hides it). The
  picture itself stays clean for streaming; F2 puts a help bar in the picture if you want one.
    1-5        cameras: side, high side, blue end, orange end, top          A   auto camera (cycles them)
    F          free camera: hold the right mouse button to look, W A S D to move, Q / E down / up, Shift faster
    Wheel      zoom          Tab   next live match          H   the spectator hub
    F11        full screen   F1    controls window   F2  help bar in the picture   Esc  leave full screen
  A game controller works too: an Xbox controller, or a PlayStation 4 controller over USB or Bluetooth
  (cross = A, circle = B, square = X, triangle = Y, L1 / R1 = LB / RB, Share = View, Options = Menu):
    A  next live match   B  the hub   X  auto camera   Y  free camera   LB / RB or D-pad left / right  cameras
    Triggers  zoom       View  help bar in the picture   Menu  full screen
    Free camera: left stick moves, right stick looks, LB / RB down / up, click the left stick to go faster
  V          view layers: FULL, NO WALLS (the court's outline instead of its glass), MINIMAL (no stadium, strike
             zones, spawners or scoreboard), KEY (only the players and the balls, transparent behind them)
  (controller: D-pad up / down cycles the view layers)
  OBS: VIEW LAYERS > KEY, and a Game Capture source (Mode: Capture specific window, Window:
  [ProjectArena.exe] Project Arena - Spectator) with "Allow Transparency" ticked. Nothing behind the players, so no
  outfit or glow colour can clash with a key; the score panels and glows stay see-through over your background.
  (The window itself looks black behind the players in this mode; OBS sees the transparency.)
  Moving backgrounds to put behind the players (a Tron grid and a dark waterfall, each with several scenes and looks)
  and a step-by-step OBS guide are in the "streaming" folder: streaming\README.md.
  R          the win screen (controller: click the right stick), on any camera:
             SPLIT        the winner and the loser side by side, each alone in a close-up
             WINNER       the camera flies to the winner, their name and WINS! over the picture
             YOUR CAMERA  the camera stays where it is, the winner's name and WINS! over it
  M          the VS screen: the two players' portraits facing each other, VS, and their career statistics (from the
             community server: wins, throw accuracy, blocks, top speed, hits and catches; players can delete theirs,
             docs/PRIVACY.md). It comes up by itself at
             the fist bump and the countdown; M shows it now (and keeps it on), M again turns it off.
  Each spectator window has its own settings, so a stream can run several (one per OBS source), e.g.
    ProjectArena.exe --spectate --layer 3 --winscreen split
    ProjectArena.exe --spectate --layer 3 --winscreen winner
  (--layer 0-3 FULL / NO WALLS / MINIMAL / KEY,
  --winscreen split / winner / camera). Add --tag NAME to each so its window is "Project Arena - Spectator - NAME"
  and each OBS source can pick its own window.
  Streaming: capture only the "Project Arena - Spectator" window in OBS (Window Capture); the controls window stays
  off the stream. Your microphone is never sent.
  Another community server for this session: ProjectArena.exe --spectate --server host:port

