"""CLIPS on the headset without the game (a developer's tool; the headset needn't be worn): builds
app/tests/cliptest_android.cpp with the clip encoder (app/src/clip_android.cpp, clip.cpp) for the headset, runs it over
adb (it makes three 3 s test clips, one after another with one encoder as the game does, the wide ones with a sound through its AAC
encoder, and reads them back), then copies the clips to
build/tests/cliptest/ to look at on the PC (tools/mp4_frames.exe).
Usage: python -I tools/run_cliptest_android.py [--serial SERIAL]"""
import argparse
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ap = argparse.ArgumentParser()
ap.add_argument('--serial', default='')
args = ap.parse_args()

SDK = os.environ.get('ANDROID_HOME', r'C:\Android\sdk')
NDK = os.environ.get('ANDROID_NDK_HOME', os.path.join(SDK, 'ndk', '26.3.11579264'))
CXX = os.path.join(NDK, 'toolchains', 'llvm', 'prebuilt', 'windows-x86_64', 'bin', 'clang++.exe')
ADB = os.path.join(SDK, 'platform-tools', 'adb.exe')
out = os.path.join(ROOT, 'build', 'tests', 'cliptest')
os.makedirs(out, exist_ok=True)
exe = os.path.join(out, 'cliptest')
src = [os.path.join(ROOT, 'app', 'tests', 'cliptest_android.cpp'), os.path.join(ROOT, 'app', 'src', 'clip_android.cpp'),
       os.path.join(ROOT, 'app', 'src', 'clip.cpp')]
b = subprocess.run([CXX, '--target=aarch64-linux-android29', '-std=c++17', '-O2', '-fPIE', '-pie', '-I' + os.path.join(ROOT, 'app', 'src')]
                   + src + ['-lmediandk', '-static-libstdc++', '-o', exe], capture_output=True, text=True)
if b.returncode:
    print(b.stdout[-3000:], b.stderr[-3000:])
    sys.exit('build failed')
adb = [ADB] + (['-s', args.serial] if args.serial else [])
env = dict(os.environ, MSYS_NO_PATHCONV='1')
subprocess.run(adb + ['push', exe, '/data/local/tmp/cliptest'], check=True, capture_output=True, env=env)
subprocess.run(adb + ['shell', 'chmod 755 /data/local/tmp/cliptest'], check=True, env=env)
r = subprocess.run(adb + ['shell', '/data/local/tmp/cliptest'], capture_output=True, text=True, env=env)
print(r.stdout.strip())
if r.stderr.strip():
    print(r.stderr.strip()[-2000:])
for n in ('cliptest_wide.mp4', 'cliptest_tall.mp4', 'cliptest_again.mp4'):
    subprocess.run(adb + ['pull', '/data/local/tmp/' + n, os.path.join(out, n)], capture_output=True, env=env)
    subprocess.run(adb + ['shell', 'rm -f /data/local/tmp/' + n], env=env)
subprocess.run(adb + ['shell', 'rm -f /data/local/tmp/cliptest'], env=env)
sys.exit(r.returncode)
