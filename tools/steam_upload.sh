#!/usr/bin/env bash
# Uploads the PC VR build to Steam (SteamPipe) and sets it live on the BETA branch, for testers to try before it goes
# to everyone. Making it the default build is done by hand in Steamworks (App Admin > SteamPipe > Builds).
#
# Usage: ./tools/steam_upload.sh            (after ./tools/make_release.sh --github-only, which builds build/pc/ProjectArena)
#
#        ./tools/steam_upload.sh --prepare  makes the folder Steam would get (build/steam/content) and stops: no sign-in,
#                                           nothing uploaded. PA_STEAM_CONTENT=<folder> takes another PC build.
#
#        ./tools/steam_upload.sh --first    the very first upload: sets it live nowhere, as Steamworks offers "Create new app
#                                           branch" only once there is a build (seen 2026-12-26). Then make "beta" there.
#
# It refuses a developers' build (tools/check_release_binary.py): build with PA_PLAYERS=1 set, as make_release.sh does.
#
# Needs, once (the owner's steps):
#   1. Steamworks approval, the app's App ID and its Windows depot ID (Steamworks > App Admin > SteamPipe > Depots),
#      and, after the first upload (--first), a branch called "beta" (SteamPipe > Builds; a password is optional).
#   2. steamcmd from Valve (partner.steamgames.com/doc/sdk/uploading), unzipped to ~/steamcmd (or set STEAMCMD).
#   3. ~/.projectarena-steam.cfg with three lines (kept out of the repository):
#        APP_ID=<the App ID>
#        DEPOT_ID=<the Windows depot ID>
#        STEAM_USER=<the Steam account that uploads builds>
#   Valve reviews the DEFAULT branch, not beta: before the first review, make the build the default one there.
#   The first upload asks for that account's password and Steam Guard code in steamcmd itself (they are typed there,
#   never stored here); steamcmd remembers the sign-in after that.
#
# The same build as the GitHub zip, without the OBS backgrounds (its "streaming" folder: a separate download on GitHub; the
# owner, 2026-12-26) and with a README of its own (tools/steam_readme.py). The game sees that Steam installed it (its
# folder is under steamapps) and turns
# its own UPDATE NOW off, and its version line and bug reports say Steam.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CFG="${PROJECTARENA_STEAM_CFG:-$HOME/.projectarena-steam.cfg}"
STEAMCMD="${STEAMCMD:-$HOME/steamcmd/steamcmd.exe}"
VER=$(sed -n 's/.*android:versionName="\([^"]*\)".*/\1/p' "$ROOT/app/AndroidManifest.xml")
BUILT="${PA_STEAM_CONTENT:-$ROOT/build/pc/ProjectArena}"
WORK="$ROOT/build/steam"
CONTENT="$WORK/content"   # what Steam gets, made afresh each time
PREPARE=0; LIVE=beta
case "${1:-}" in "") ;; --prepare) PREPARE=1 ;; --first) LIVE="" ;; *) echo "unknown option $1" >&2; exit 1 ;; esac

if [ "$PREPARE" = 0 ]; then
[ -f "$CFG" ] || { echo "no $CFG yet: see the top of this script (App ID, depot ID, Steam account)" >&2; exit 1; }
APP_ID=$(sed -n 's/^APP_ID=\([0-9]*\).*/\1/p' "$CFG")
DEPOT_ID=$(sed -n 's/^DEPOT_ID=\([0-9]*\).*/\1/p' "$CFG")
STEAM_USER=$(sed -n 's/^STEAM_USER=\(.*\)$/\1/p' "$CFG" | tr -d '\r')
[ -n "$APP_ID" ] && [ -n "$DEPOT_ID" ] && [ -n "$STEAM_USER" ] || { echo "$CFG needs APP_ID, DEPOT_ID and STEAM_USER" >&2; exit 1; }
[ -x "$STEAMCMD" ] || [ -f "$STEAMCMD" ] || { echo "steamcmd not found at $STEAMCMD (set STEAMCMD)" >&2; exit 1; }
fi
[ -f "$BUILT/ProjectArena.exe" ] || { echo "no PC build at $BUILT: run ./tools/make_release.sh --github-only first" >&2; exit 1; }
# the build must be this version's (a stale folder would ship old code)
grep -aq "$VER" "$BUILT/ProjectArena.exe" || { echo "$BUILT/ProjectArena.exe is not $VER: build it again" >&2; exit 1; }

# players' builds only: a developers' build has the test page in it (2026-12-26: one was nearly sent)
python -I "$(cygpath -w "$ROOT/tools/check_release_binary.py")" "$(cygpath -w "$BUILT/ProjectArena.exe")" || {
  echo "NOT uploaded: $BUILT/ProjectArena.exe is not a players' build. Build it with PA_PLAYERS=1 set." >&2; exit 1; }

rm -rf "$CONTENT"
mkdir -p "$CONTENT"
cp "$BUILT/ProjectArena.exe" "$BUILT/LICENSE.txt" "$BUILT/NOTICE.txt" "$CONTENT/"   # (named one by one: no strays)
cp -r "$BUILT/assets" "$CONTENT/assets"
python -I "$ROOT/tools/steam_readme.py" "$(cygpath -w "$ROOT/docs/PC_README.txt")" "$(cygpath -w "$CONTENT/README.txt")"
if [ "$PREPARE" = 1 ]; then echo "ready, not uploaded: $CONTENT ($VER, $(du -sh "$CONTENT" | cut -f1))"; exit 0; fi

mkdir -p "$WORK/output"
W() { cygpath -w "$1" | sed 's/\\/\\\\/g'; }
cat > "$WORK/depot_build.vdf" <<EOF
"DepotBuild"
{
	"DepotID" "$DEPOT_ID"
	"FileMapping"
	{
		"LocalPath" "*"
		"DepotPath" "."
		"Recursive" "1"
	}
	"FileExclusion" "*.pdb"
	"FileExclusion" "update_probe.tmp"
	"FileExclusion" "*.log"
}
EOF
cat > "$WORK/app_build.vdf" <<EOF
"AppBuild"
{
	"AppID" "$APP_ID"
	"Desc" "Project Arena $VER"
	"ContentRoot" "$(W "$CONTENT")"
	"BuildOutput" "$(W "$WORK/output")"
	"SetLive" "$LIVE"
	"Depots"
	{
		"$DEPOT_ID" "$(W "$WORK/depot_build.vdf")"
	}
}
EOF
echo "uploading Project Arena $VER (app $APP_ID, depot $DEPOT_ID) to Steam as $STEAM_USER (live on: ${LIVE:-nothing yet}) ..."
"$STEAMCMD" +login "$STEAM_USER" +run_app_build "$(cygpath -w "$WORK/app_build.vdf")" +quit
if [ -z "$LIVE" ]; then
  echo "done: Project Arena $VER is on Steam, live nowhere yet. Steamworks > SteamPipe > Builds: set it live on"
  echo "default (needed before other branches can be made), then create the branch beta and set it live there too."
  exit 0
fi
echo "done: Project Arena $VER is live on the beta branch. Test it (Steam > Project Arena > Properties > Betas), then"
echo "make it the default build in Steamworks (App Admin > SteamPipe > Builds) when it's good."
