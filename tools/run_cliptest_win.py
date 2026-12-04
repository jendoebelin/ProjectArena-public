"""CLIP SOUND's timing on the PC and the headset (a developer's tool): the clips' encoders each make a 3 s clip whose
sound clicks each half second (app/tests/cliptest_win.cpp here; tools/run_cliptest_android.py's on the headset, if
build/tests/cliptest/cliptest_wide.mp4 is there), then tools/mp4_frames.exe reads each one's sound back as Windows
plays it: the clicks must land on the half seconds (within 5 ms), the sound in step with the pictures.
Usage: python -I tools/run_cliptest_win.py"""
import os
import struct
import subprocess
import sys
import wave

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
out = os.path.join(ROOT, 'build', 'tests', 'cliptest')
os.makedirs(out, exist_ok=True)
vc = r'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat'
exe = os.path.join(out, 'cliptest_win.exe')
src = ' '.join('"%s"' % os.path.join(ROOT, *p) for p in (('app', 'tests', 'cliptest_win.cpp'), ('app', 'src', 'clip_win.cpp'),
                                                       ('app', 'src', 'clip.cpp')))
b = subprocess.run('call "%s" >nul && cl /nologo /std:c++17 /O2 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /Fe"%s" /Fo"%s\\\\" %s '
                   'mfplat.lib mfreadwrite.lib mfuuid.lib ole32.lib' % (vc, exe, out, src), shell=True, capture_output=True, text=True)
if b.returncode:
    print(b.stdout[-3000:], b.stderr[-3000:])
    sys.exit('build failed')
pc = os.path.join(out, 'cliptest_pc.mp4')
r = subprocess.run([exe, pc], capture_output=True, text=True)
print(r.stdout.strip())
if r.returncode:
    sys.exit('the PC clip failed')
frames = os.path.join(ROOT, 'build', 'tests', 'mp4_frames.exe')
ok = True
for clip in (pc, os.path.join(out, 'cliptest_wide.mp4')):
    if not os.path.exists(clip):
        continue
    wav = clip[:-4] + '.wav'
    print(subprocess.run([frames, clip, wav], capture_output=True, text=True).stdout.strip())
    w = wave.open(wav)
    n, ch, rate = w.getnframes(), w.getnchannels(), w.getframerate()
    s = struct.unpack('<%dh' % (n * ch), w.readframes(n))
    w.close()
    on, i = [], 0
    while i < n:
        if abs(s[i * ch]) > 0.4 * 32767:
            on.append(i / rate)
            i += rate // 4
        else:
            i += 1
    late = [t - round(t * 2) / 2 for t in on]
    good = len(on) >= 5 and all(abs(x) < 0.005 for x in late)
    ok &= good
    print('%s: clicks at %s: %s' % (os.path.basename(clip), ', '.join('%.4f' % t for t in on),
                                    'in step' if good else 'NOT in step (%.1f ms off)' % (1000 * max(late, key=abs) if late else 0)))
sys.exit(0 if ok else 1)
