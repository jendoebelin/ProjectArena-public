"""FAQ pictures: each menu page drawn by the PC app's picture mode, the button to press under the pointer (--hover)."""
import os, subprocess, sys
from PIL import Image

EXE = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "build", "pc", "ProjectArena", "ProjectArena.exe")
OUT = sys.argv[1] if len(sys.argv) > 1 and not sys.argv[1].startswith("-") else "faq_pics"

SHOTS = [
    # name, --menu, --hover (None: no hover)
    ('title', 'title', 'PLAY PRACTICE'),
    ('title_stats', 'title', 'MY STATS'),
    ('title_settings', 'title', 'SETTINGS'),
    ('title_multi', 'title', 'MULTIPLAYER'),
    ('title_training', 'title', 'TRAINING'),
    ('title_avatar', 'title', 'CUSTOMIZE AVATAR'),
    ('title_name', 'title', 'CHANGE NAME'),
    ('rooms_host', 'mp', 'HOST A ROOM'),
    ('rooms_join', 'mp', 'JOIN'),
    ('choose_room', 'rulesprac', None),
    ('card_custom', 'simplesquare', 'CUSTOM SETTINGS'),
    ('card_effort', 'simplesquare', 'STANDARD'),
    ('card_knuckle', 'simplesquare', 'KNUCKLE GUARDS'),
    ('card_shields', 'simplesquare', 'SHIELDS'),
    ('card_saves', 'simplesquare', 'MY SAVES'),
    ('card_allstd', 'simplesquare', 'ALL STANDARD'),
    ('blitz_card', 'simpleblitz', None),
    ('custom_simple', 'options', 'SIMPLE SETUP'),
    ('custom_knuckles', 'options', 'KNUCKLES:'),
    ('custom_defaults', 'options', 'DEFAULTS'),
    ('saves', 'roomsaves', 'SAVE HERE'),
    ('saves_send', 'roomsavessend', 'SEND'),
    ('send_offer', 'sendoffer', 'SAVE AS 1'),
    ('settings_voice', 'settings', 'VOICE AND MUTES'),
    ('settings_room', 'settings', 'ROOM:'),
    ('settings_ctl', 'settings', 'CONTROLLERS'),
    ('settings_gfx', 'settings', 'GRAPHICS AND VIEW'),
    ('settings_pt', 'settings', 'PASSTHROUGH'),
    ('settings_defaults', 'settings', 'DEFAULTS'),
    ('settings_botfill', 'settings', 'BOT FILLS IN'),
    ('voice_mode', 'voice', 'VOICE: PUSH'),
    ('voice_talkbtn', 'voice', 'TALK BUTTON'),
    ('voice_muteall', 'voice', 'MUTE ALL'),
    ('voice_muted', 'voice', 'MUTED PLAYERS'),
    ('ctl_buttons', 'controllers', 'BUTTONS'),
    ('ctl_hands', 'controllers', 'HANDS:'),
    ('buttons', 'buttons', None),
    ('hands', 'hands', None),
    ('graphics', 'graphics', 'HIT EFFECTS'),
    ('graphics_edges', 'graphics', 'SMOOTH EDGES'),
    ('passthrough', 'passthrough', None),
    ('spectate', 'spectate', None),
    ('stats', 'stats', None),
    ('effort', 'effort', None),
    ('replays', 'replays', 'SAVE THIS MATCH'),
    ('replays_my', 'replays', 'MY REPLAYS'),
    ('myreplays', 'myreplays', None),
    ('myclips', 'myclips', None),
    ('report', 'report', 'MUTE'),
    ('bug', 'bug', None),
    ('help', 'help', None),
    ('trainlist', 'trainlist', None),
]


def shoot(name, menu, hover):
    ppm = os.path.join(OUT, name + '.ppm')
    cmd = [EXE, '--selftest', ppm, '--menu', menu]
    if hover:
        cmd += ['--hover', hover]
    subprocess.run(cmd, cwd=os.path.dirname(EXE), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=240)
    im = Image.open(ppm).convert('RGB')
    im.save(os.path.join(OUT, name + '.png'))
    os.remove(ppm)


if __name__ == '__main__':
    only = set(sys.argv[1:])
    for n, m, h in SHOTS:
        if only and n not in only:
            continue
        shoot(n, m, h)
        print(n)
