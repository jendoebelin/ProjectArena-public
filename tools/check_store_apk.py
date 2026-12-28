"""Check an APK against Meta Horizon Store manifest rules (VRC.Quest.Packaging.1 / .4) before uploading.
Rules from https://developers.meta.com/horizon/resources/publish-mobile-manifest/ (checked October 2026).

    python -I tools/check_store_apk.py build/ProjectArena-release-open.apk [--release] [--store | --github]
--store: the Meta upload must carry the entitlement check (Meta's lib/arm64-v8a/libovrplatformloader.so, VRC.Quest.Security.1);
--github: the GitHub / SideQuest APK must not (sideloaded copies never check, and Meta's SDK isn't ours to share there).
With --release, either of the two must have the gauntlets' shield casters too: their files and the code that draws them.
"""
import os
import re
import subprocess
import sys
import zipfile

# the gauntlets' shield casters (0.3.33; build.sh, app/assets_aster_quest): a Quest release without them looks whole to every
# other check (the 0.3.33 review, 2026-12-26)
CASTER = ['aster_cuff_left.mdl', 'aster_cuff_right.mdl'] + ['shieldcaster_%s.%s' % (part, ext) for part in (
    'mount_foot', 'hinge_rocker', 'housing', 'lid', 'piston_slider', 'fixed_drawbar', 'guide_rail', 'wing_runner', 'wing_sleeve',
    'wing_tongue') for ext in ('mdl', 'lod')]
AAPT2 = os.path.join(os.environ.get('ANDROID_HOME', r'C:\Android\sdk'), 'build-tools', '34.0.0', 'aapt2.exe')


def main():
    apk = sys.argv[1]
    release = '--release' in sys.argv
    badging = subprocess.run([AAPT2, 'dump', 'badging', apk], capture_output=True, text=True).stdout
    tree = subprocess.run([AAPT2, 'dump', 'xmltree', '--file', 'AndroidManifest.xml', apk], capture_output=True, text=True).stdout
    fails = []

    def need(ok, what):
        print('  %s %s' % ('ok  ' if ok else 'FAIL', what))
        if not ok:
            fails.append(what)

    m = re.search(r"sdkVersion:'(\d+)'", badging)
    t = re.search(r"targetSdkVersion:'(\d+)'", badging)
    c = re.search(r"compileSdkVersion='(\d+)'", badging)
    need(m and 29 <= int(m.group(1)) <= 34, 'minSdkVersion 29..34 (32 recommended): %s' % (m.group(1) if m else '?'))
    need(t and int(t.group(1)) == 34, 'targetSdkVersion 34 (required for apps created after 1 March 2026): %s' % (t.group(1) if t else '?'))
    need(not c or int(c.group(1)) >= int(t.group(1) if t else 0), 'compileSdkVersion absent or >= target: %s' % (c.group(1) if c else 'absent'))
    need(re.search(r'installLocation\(0x010102b7\)=0\b', tree) is not None, 'installLocation auto')
    need(re.search(r"uses-feature: name='android.hardware.vr.headtracking'", badging) is not None and
         re.search(r'android\.hardware\.vr\.headtracking[\s\S]{0,200}required\(0x0101028e\)=true', tree) is not None,
         'uses-feature android.hardware.vr.headtracking required=true version=1')
    need('com.oculus.supportedDevices' in tree, 'meta-data com.oculus.supportedDevices')
    # the store's upload checker: features that need a matching permission (rejected otherwise)
    for feature, perm in (('oculus.software.handtracking', 'com.oculus.permission.HAND_TRACKING'),):
        if feature in tree:
            need(perm in tree, 'uses-feature %s needs uses-permission %s' % (feature, perm))
    need('com.oculus.intent.category.VR' in tree and 'android.intent.action.MAIN' in tree, 'launcher intent: MAIN + com.oculus.intent.category.VR')
    need(re.search(r'excludeFromRecents\(0x01010017\)=true', tree) is not None, 'excludeFromRecents true')
    debuggable = re.search(r'debuggable\(0x0101000f\)=true', tree) is not None
    if release:
        need(not debuggable, 'not debuggable (release)')
    lab = re.search(r"application: label='([^']*)'", badging)
    need(lab is not None and lab.group(1).strip() != '', 'application label: %s' % (lab.group(1) if lab else '?'))
    with zipfile.ZipFile(apk) as z:
        meta = 'lib/arm64-v8a/libovrplatformloader.so' in z.namelist()
        libs = sorted(n for n in z.namelist() if n.startswith('lib/'))
        if release:   # (0.3.28's slimmer assets, all of them: a packing step that failed had shipped the raw ones; review 12-03)
            mdl = [n for n in z.namelist() if n.startswith('assets/') and n.endswith('.mdl')]
            tex = [n for n in z.namelist() if n.startswith('assets/tex/') and n.endswith('.tex')]
            wav = [n for n in z.namelist() if n.startswith('assets/') and n.lower().endswith('.wav')]
            # a model the packer keeps whole on purpose (packing it would move it past its limits: stadium_fx's soft
            # lines since 96beef7, 2026-12-05, 0.68 texels against 0.5) counts as packed; one it would pack doesn't,
            # nor one it can't read (empty, cut short, not a model: the 0.3.29 review, 12-07); an empty model stays whole
            sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
            import compress_models

            def packed(raw):
                if raw[:4] == b'SMDQ':
                    return True
                out, dm = compress_models.convert(raw)
                if dm is not None:
                    return out is None
                m = compress_models.parse(raw)
                return m is not None and m['nv'] == 0
            slim = sum(packed(z.read(n)) for n in mdl)
            astc = sum(z.open(n).read(4) == b'STXA' for n in tex)
            adpcm = sum(z.open(n).read(22)[20:22] == b'\x11\x00' for n in wav)   # (its fmt chunk's format: 0x11, IMA ADPCM)
            need(mdl and slim == len(mdl), 'the models slim (SMDQ): %d of %d' % (slim, len(mdl)))
            need(tex and astc >= len(tex) // 2, 'the textures as ASTC (STXA; a few stay raw): %d of %d' % (astc, len(tex)))
            need(wav and adpcm >= len(wav) // 2, 'the sounds as IMA ADPCM: %d of %d' % (adpcm, len(wav)))
        if release and ('--store' in sys.argv or '--github' in sys.argv):
            there = sum('assets/' + n in z.namelist() for n in CASTER)
            lib = 'lib/arm64-v8a/libprojectarena.so'
            drawn = lib in z.namelist() and b'shieldcaster_housing' in z.read(lib)
            need(there == len(CASTER) and drawn, "the gauntlets' shield casters: %d of %d files, the game %s" % (
                there, len(CASTER), 'draws them' if drawn else "doesn't draw them (built with PA_ASTER_QUEST_PORT=0?)"))
    extra = [n for n in libs if n.rsplit('/', 1)[-1] not in ('libprojectarena.so', 'libopenxr_loader.so', 'libovrplatformloader.so')]
    need(not extra, "only the game's own native libraries: %s" % (', '.join(extra) if extra else 'yes'))
    if '--store' in sys.argv:
        need(meta, "the entitlement check: Meta's libovrplatformloader.so in the APK (./build.sh release open store)")
    if '--github' in sys.argv:
        need(not meta, "no entitlement check in the GitHub / SideQuest APK (no Meta SDK library)")
    size = os.path.getsize(apk)
    need(size < 1 << 30, 'APK under 1 GB: %.1f MB' % (size / 1e6))
    print('store manifest check: %s' % ('PASS' if not fails else 'FAIL (%d)' % len(fails)))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
