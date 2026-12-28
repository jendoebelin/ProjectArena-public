"""The Steam copy's README.txt, from docs/PC_README.txt: Steam installs and updates the game, and the OBS backgrounds
(the "streaming" folder) are a separate download (the owner, 2026-12-26). Stops if the PC README's wording has moved.

Usage: python -I tools/steam_readme.py <PC README> <out>
"""
import sys


def between(s, start, end, new):
    if s.count(start) != 1 or s.find(end, s.find(start)) < 0:
        sys.exit('steam_readme.py: the PC README no longer has "%s" ... "%s": fix this script' % (start, end))
    i = s.index(start)
    return s[:i] + new + s[s.index(end, i):]


s = open(sys.argv[1], encoding='utf-8').read()
s = between(s, 'Install\n', 'Play together\n', '''Start
  1. Start SteamVR (or Quest Link) and put the headset on.
  2. Press Play in your Steam library. A window on the desktop shows what the headset sees.
  Steam keeps the game up to date. Your settings are kept in %APPDATA%\\ProjectArena.

''')
s = between(s, '  Moving backgrounds to put behind the players', '  R          the win screen', '''  Moving backgrounds to put behind the players and a step-by-step OBS guide are a separate download, the streaming kit
  (ProjectArena-<version>-streaming-kit.zip), on the project's release page.
''')
if 'streaming folder' in s or '"streaming"' in s or 'streaming\\' in s or 'nzip' in s:
    sys.exit('steam_readme.py: the Steam README still speaks of the zip or the streaming folder: fix this script')
open(sys.argv[2], 'w', encoding='utf-8', newline='\r\n').write(s)
