# Installing Project Arena

## Meta Quest (Quest 2, 3, 3S, Pro)

**From the Meta Horizon Store (free, no developer mode):**
1. On your phone or computer, signed in to the Meta account your headset uses, open
   **https://www.meta.com/experiences/1342896058915258/** and press **Get**. (Or in the headset: the **Store**, **Project Arena**, **Get**.)
2. Start it from your **Library**. Updates arrive automatically.

(Help and news: the Discord server, https://discord.gg/KuNkSbVHzh, or email **vrsportsfan@gmail.com**.)

The release page has a step-by-step `README-Quest.txt` for both ways.

**Sideloading the APK (developer mode):**
1. Turn on developer mode once: Meta Horizon phone app → **Devices** → your headset → **Headset settings** →
   **Developer mode** (you may be asked to create a free developer organization first). Restart the headset.
2. Install with SideQuest (https://sidequestvr.com/setup-howto: plug the headset in, allow USB debugging, click the
   install-APK icon and pick `ProjectArena-<version>.apk`), or with adb: `adb install -r ProjectArena-<version>.apk`.
3. In the headset: **Library** → **Unknown Sources** → **Project Arena**.

### Trying quad views on Quest

Open **Settings → Graphics and View → Quad Views (QVFR)**. The default is **Off**, which uses the existing stereo renderer
and your saved foveation level. Select the button once, then **Quit Game** and relaunch. The button shows **On** when
the headset is displaying quad views. Select it again and relaunch to return to stereo.

Quad views give each eye a wide view and a sharper central inset that the headset blends into it. If the headset cannot
start this mode, the game uses stereo and shows **Unavailable**. You can clear a saved request from that same button.

To compare the modes, keep the headset refresh rate and graphics settings the same. Play the same practice drill with
each mode, watching a ball cross the edge of your view. Compare app GPU frame time and dropped frames during play.

## PICO (PICO 4, 4 Pro, 4 Ultra)

The PICO version is on the GitHub release and SideQuest as `ProjectArena-<version>-pico.apk`, with a step-by-step
`README-PICO.txt`. PICO's own store is to follow, after PICO's review. It is the same game, and online it uses the
same community server as Quest and PC.

**Installing the APK (developer mode):**
1. Sign the headset in to your PICO account: PICO needs it to run an app installed by hand.
2. Turn on developer mode once: on the headset, **Settings → General → About**, press **Software Version** several
   times until **Developer** appears, then in **Developer** turn on **USB Debug**. (PICO 4 Ultra: **Control Center →
   Settings → About**.)
3. Connect the headset to a computer with a USB-C cable, put it on and allow USB debugging if it asks.
4. Install with adb: `adb install -r ProjectArena-<version>-pico.apk`, or with SideQuest
   (https://sidequestvr.com/setup-howto: click the install-APK icon and pick the file).
5. In the headset: open your **Library** and start **Project Arena**. If it isn't with your other apps, look for the
   list of apps from unknown sources.

On PICO the left controller's menu button opens the menus, and **B** re-centres you (holding the Home button does
too). PASSTHROUGH isn't in the PICO version yet. **SETTINGS → GRAPHICS AND VIEW → RESOLUTION** (1X, 1.25X as
standard, 1.5X) sets how sharp the picture is; a change shows the next time the game starts.

## PC VR (SteamVR: Valve Index, Vive, Windows Mixed Reality; or Meta Quest Link)

1. Download `ProjectArena-<version>-PC.zip` from the GitHub release and unzip it anywhere (keep the `assets` folder
   next to the exe).
2. Start SteamVR (or Quest Link) and put your headset on.
3. Run `ProjectArena.exe`. Settings, avatar and log live in `%APPDATA%\ProjectArena`.

Quest and PC players meet in the same rooms online.

**No headset? Watch instead.** Without a headset connected (or with `ProjectArena.exe --spectate`) the PC version
opens a spectator window: it finds a live match on the community server and shows it with names and the score.
Keys:

- **1-9** cameras (fixed views; **6** and **7** are the two players' own eyes, **8** CORNER and **9** COURTSIDE), **A** auto
  camera, **Tab** next match, **H** hub.
- **F** (or **0**) free camera: **hold the right mouse button and move the mouse to look around**, **W A S D** to
  move, **Q / E** down and up, **Shift** faster. The fixed cameras don't turn; only the free camera does.
- **Mouse wheel** zooms (in every camera).
- **Ctrl + 1-8** saves the view as one of MY CAMERAS, **Shift + 1-8** shows it.
- **V** view layers, **R** win screen, **M** VS screen, **O** scoreboard (banner, corner, jumbotron), **C** selfie, **F11** full screen, **F1** the controls window,
  **F2** the help bar.
- A game controller works too: in the free camera the left stick moves, the right stick looks, **LB / RB** down and
  up, and a left stick click is faster.

Streamers: capture the window in OBS.

## Playing

- Stand in a clear space of about 2 x 2 m. The first launch shows **HOW TO PLAY**.
- You start in the **lobby**: a balcony over the practice court where two bots play, with the main menu open. Point
  at the court and pull the trigger to play the bot. **LOBBY** (top of the side menu) brings you back; **QUIT GAME**
  is at its bottom.
- **MENU** (left controller) opens the menus. **B** or a thumbstick click re-centres you; holding the Meta button
  does too.
- **PLAY PRACTICE**: you against the bot. **CUSTOMIZE AVATAR**: your look, which other players see. Its **PRESET**
  row ends in **COUNTRY FLAG**: a team kit in your country's colours, chosen in the **COUNTRY** row under it (the
  countries you choose most come first, then A to Z). **MY LOOKS** keeps up to three looks: **SAVE** puts the look
  you have on into a slot, **WEAR** puts it back on, **CLEAR** empties the slot.
- **SOUND STUDIO** (next to CUSTOMIZE AVATAR): try new sounds in the moment they play and vote on them (ONLINE: ON for
  the community's); try your own `.wav` files (WAV only) from the game's `my_sounds` folder; propose your own
  (`docs/SOUND_STUDIO.md`).
- **MY STATS** (side menu): your career from online matches against other players. Other players and spectators see
  these numbers too; **DELETE MY STATS** erases them (`docs/PRIVACY.md`).
- **MULTIPLAYER**:
  - **ONLINE: ON** shows rooms on the community server (the game connects to it by default); **ONLINE: OFF**
    shows rooms on your home Wi-Fi.
  - **HOST A ROOM** opens a room. You start in its waiting area: press **JOIN QUEUE** (the red button in front of
    you) to play. Others pick your room and press **JOIN**, then **JOIN QUEUE**.
  - Two players start face to face in the centre: hold your trigger and **bump fists** (or wait 10 seconds).
  - **FORFEIT MATCH** takes you back to the waiting area. **SPECTATE GAMES** shows every live match.
  - Playing someone far away? **SETTINGS → GRAPHICS AND VIEW → BALL LOOK-AHEAD ONLINE** (experimental, off by
    default): in someone else's room your throws leave your hand at once and their ball is shown where it really is.
- Voice chat in a room: hold the **left grip** to talk, or the button you give it (SETTINGS → CONTROLLERS →
  BUTTONS, where every button's job is chosen, LEFT-HANDED too; open mic and mutes: VOICE AND MUTES).
- Something wrong? **MENU → REPORT BUG** sends a short note and the game's recent log to us. Someone behaving
  badly? **MENU → REPORT PLAYER** (report or mute them, or **VOTE TO REMOVE** them from your arena: it takes more than
  half of the other people in the room). A mute is kept: they stay muted whenever you meet them, even under a new
  name, until you unmute them in **SETTINGS → VOICE AND MUTES → MUTED PLAYERS**.

## Updating and uninstalling

Store installs update themselves; sideloaded APKs update by installing the new APK the same way (your avatar, name
and settings are kept). Uninstall: Settings → Apps → Installed apps → Project Arena.

A store copy and a copy installed by hand (from GitHub or SideQuest) are signed with different keys, on Quest and
on PICO alike, so one can't be installed over the other. To change from one to the other, uninstall the one you
have first. Uninstalling removes what the game keeps on the headset.
