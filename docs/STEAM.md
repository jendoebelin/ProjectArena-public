# Project Arena on Steam

Steam gets the **PC VR build**, the same one as the GitHub zip but without the OBS backgrounds (the `streaming` folder: a
separate download on GitHub; the owner, 2026-12-26) and with its own README (tools/steam_readme.py). Steam can't install on a standalone Quest: Quest
owners play the Steam copy as PC VR (Link cable, Air Link or Virtual Desktop), and the standalone Quest build stays on
the Meta store, SideQuest and GitHub. Everyone plays together on the same server.

The game knows when Steam installed it (its folder is under `steamapps`, or Steam started it): it turns its own
UPDATE NOW off (Steam updates it), and says **STEAM** after its version and in bug reports.

Each new build goes to a **beta branch** for testers before it goes to everyone. It comes out as a **full
release**, not Early Access (the owner, 2026-12-26).

## The branch and its workflow (from 2026-12-26, the owner a Steamworks partner)

Steam has its own branch, `steam`, its own worktree (%USERPROFILE%\PA_steam) and its own session, as PICO has:
- **Shared game code** (app/src, shaders, assets) is changed on dev (experimental-crossplay) only. `steam` takes it by
  merging dev. A fix the PC version needs is reported to the dev session, which makes it for everyone.
- **Steam's own** (docs/STEAM.md, tools/steam_upload.sh, tools/gen_steam_art.py, store texts and art, anything in the game
  that only a Steam copy uses, behind PA_STEAM) is the Steam session's.
- **Before** a room test, a heavy build, a push or an upload: tell the dev session. One room test at a time.
- **Pushes, uploads and store changes** only on the owner's word. Passwords, Steam Guard codes, the fee, tax and bank forms,
  agreements and the Release button are the owner's, in the owner's own window.
- **Same rules as every release:** the same version number and server as the others, tests and a review before a build goes out.

First work, in this order:
1. What Steam asks today (read in Valve's documentation 2026-12-26; the section below).
2. The content survey: Steam asks about content made with AI that ships with the game (art, sound, music, text). List what
   ships, from the credits and asset records, for the owner to answer truthfully (the menu music is Suno's).
3. The store page: texts, and art from real footage only (the old Steam art is staged renders and is not used).
4. The PC build in SteamVR with a real headset: the check at the end of this file, and the frame rate.
5. A Steam copy's own needs: Steam updates it (UPDATE NOW is off already); whether anything of Steamworks' SDK is wanted.
6. The first upload to the `beta` branch, installed from Steam and played, before anyone else gets it.

Still the owner's to choose: the day.

## What Steam asks (Valve's documentation, read 2026-12-26)
- **The app fee:** US$100 for each app. The game can be released **21 days** after it is paid (the onboarding and the
  Steam Direct pages both say 21). Bank, tax and identity checks take 15 to 30 days.
- **Order:** the page and the build can be worked on in any order. Both must be approved before release.
- **Store page review:** 2 to 3 business days (Steamworks itself, 2026-12-26; the documentation says 3 to 5). Send it at least 7 business days before it should be public.
- **Coming Soon:** the approved page is public for at least two weeks before release.
- **Build review:** normally 3 to 5 business days; Steamworks itself said **up to 14** on 2026-12-26. The build
  reviewed is the one on the **default** branch, not `beta`. It can still be updated during and after the review.
- **Before the build can be sent:** the game started with Steam's own Play button and run for at least 5 minutes in the
  last 7 days, at least one trailer, an install folder, and the common redistributables answered (the game needs none:
  it is built with /MT).
- **Screenshots:** at least five tagged as **gameplay**, 1920 x 1080 or larger, 16:9. Mark at least four as suitable for all
  ages. **Trailer:** at least one marked Gameplay; it is shown first.
- **Texts:** no links, prices, dates or other games. Every feature named has to be in the build.
- **Pictures:** the capsules carry the art and the game's name, no other words; the library hero no words at all.
- **The release date** can't be changed once it is less than two weeks away.
- **Early Access** is not for a game that is finished, or that is offered elsewhere before Steam.
- **AI:** the content survey asks about AI-made art, sound, writing and translation that ships. Coding help isn't its focus.

Pages: partner.steamgames.com/doc/ gettingstarted/onboarding, gettingstarted/contentsurvey, store/review_process,
store/coming_soon, store/release_dates, store/earlyaccess, store/assets/standard, features/steamvr/settings; and the
Steamworks post "Updates to the Pre-Release Review Process" (2026-11-03).

## Once, when the app is created (the owner)
1. **App and depot:** Steamworks > App Admin > SteamPipe > Depots: note the App ID and the Windows depot ID.
2. **Beta branch:** Steamworks offers it only once there is a build. Upload the first one with
   `./tools/steam_upload.sh --first`, then in SteamPipe > Builds set it live on `default` (Steamworks makes other branches
   only after that; before release, players can't get it), then Create new app branch: `beta` (a password is optional).
3. **Launch option:** Installation > General: executable `ProjectArena.exe`, Windows, 64-bit, as a **VR** launch option
   (Steam shows VR support only when there is one). Only that one: with a second, ordinary one ("Watch matches
   (no headset)", `ProjectArena.exe`, `--spectate`, Launch (Default), Windows, 64-bit) the store page said "VR Supported"; without
   it, "VR Only" and Valve's own headset notice (tried 2026-12-26).
4. **VR:** Steamworks Settings > Application > Virtual Reality for the input binding mode; Store page > Basic Info >
   Supported Platforms > "VR Devices and Support" for OpenXR first, then the headsets, controllers and room size. The game
   suggests bindings for Touch, Index, Vive and Windows Mixed Reality controllers, the ones Valve asks for.
5. **steamcmd:** download Valve's steamcmd (partner.steamgames.com/doc/sdk/uploading) and unzip it to `~/steamcmd`.
6. **Upload settings:** `~/.projectarena-steam.cfg` (outside the repository), three lines:
   ```
   APP_ID=...
   DEPOT_ID=...
   STEAM_USER=...
   ```
7. **Store page** (drafts from Claude): the capsule art, 5+ screenshots (1920 x 1080), the trailer, descriptions, tags,
   system requirements, price (free), the content survey. No Early Access questions: it is a full release.
8. **Coming Soon:** once the page is approved, the owner posts it. It stays public for at least two weeks.
9. **The build:** uploaded, tried on `beta`, made the default build, played from Steam for 5 minutes, then sent for review.
10. When both are approved and the two weeks are over, the owner presses **Release**.

### Store art sizes (Steamworks > Store page > Graphical assets)
| Asset | Size |
|---|---|
| Header capsule | 920 x 430 |
| Small capsule | 462 x 174 |
| Main capsule | 1232 x 706 |
| Vertical capsule | 748 x 896 |
| Screenshots (at least 5) | 1920 x 1080 |
| Page background (optional) | 1438 x 810 |
| Library capsule | 600 x 900 |
| Library header | 920 x 430 |
| Library hero (no text; the middle 860 x 380 is never cropped) | 3840 x 1240 |
| Library logo | 1280 wide and/or 720 tall (transparent PNG) |

All from real footage of real play, never the picture mode's staged renders or the illustrated key art.

### Early Access questionnaire (not used: a full release was chosen, 2026-12-26; kept from the ALPHA)
- **Why Early Access?** Project Arena is a free community game built in the open: players shape it through Discord
  and bug reports sent from inside the game, and new modes and fixes come out every few days.
- **How long?** Roughly a few months, while the online modes, the first-time player experience and performance are
  finished and tested with players.
- **The full version:** the court sport with its modes (1-v-1 Basic and Advanced, FOUR CORNERS, FIREBALL BLITZ),
  TRAINING, spectating and streaming, online play across Quest and PC, polished and stable.
- **The Early Access version now:** all of the above playable; online rooms for up to eight; bots from ROOKIE to
  UNBEATABLE; regular updates.
- **Will the price change?** No: it is free and stays free.
- **Community:** the Discord, in-game REPORT BUG and REPORT PLAYER, and public release notes for every update.

## Each release (after the usual build)
1. `./tools/make_release.sh --github-only` (as now: also builds `build/pc/ProjectArena`).
2. `./tools/steam_upload.sh` (`--prepare` first, to look at what Steam gets without uploading): uploads that build and sets it live on the **beta** branch.
3. Testers (and you) try it: Steam > Project Arena > Properties > Betas > `beta`.
4. Steamworks > SteamPipe > Builds: make it the **default** build (everyone gets it).
5. Then the server's `latest_version.txt`, so no Steam player is told to update before Steam has the update.
6. GitHub release, public repo, Discord (and a Steam news post if wanted).

## SteamVR controller check (each headset family once before launch)
- [ ] Grab the ball (grip), throw it, curve it (a flick), catch it.
- [ ] Shield up, knuckle guards, a punch.
- [ ] The menu: open it, point and pull the trigger to select; A for READY in a room for four.
- [ ] Push to talk (Valve Index: a firm squeeze, mapped by a tester; Vive and WMR: the grip).
- [ ] Snap / smooth turning on the thumbstick or trackpad.
