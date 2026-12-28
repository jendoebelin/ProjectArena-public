"""Build libopus, the menu music's decoder (0.3.33; from astrobleem's Arena-Game.zip): python -I tools/build_music_opus.py
pc | quest. Without it a build plays the track as the WAV (build.sh, build_pc.bat)."""
import argparse
import os
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1] / 'third_party' / 'arena_opus'
SRC = ROOT / 'opus'
TAG = 'v1.6.1'
REV = '22244de5a79bd1d6d623c32e72bf1954b56235be'


def run(*args):
    subprocess.run(args, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('target', choices=['pc', 'quest'])
    parser.add_argument('--ndk', type=Path, help='Quest NDK directory. Defaults to ANDROID_NDK_HOME')
    options = parser.parse_args()
    target = options.target
    out = ROOT / target
    build = ROOT / ('build-' + target)
    config = ['-G', 'Visual Studio 17 2022', '-A', 'x64', '-DOPUS_STATIC_RUNTIME=ON',
              f'-DCMAKE_C_FLAGS=/DWIN32 /D_WINDOWS /d1trimfile:{SRC}\\']   # (no folder of this computer in the library)
    if target == 'quest':
        ndk = options.ndk or os.environ.get('ANDROID_NDK_HOME')
        if not ndk:
            parser.error('Quest needs --ndk PATH or ANDROID_NDK_HOME')
        cross = Path(ndk).resolve() / 'build' / 'cmake' / 'android.toolchain.cmake'
        if not cross.is_file():
            parser.error(f'Cannot find {cross}')
        config = ['-G', 'Ninja', f'-DCMAKE_TOOLCHAIN_FILE={cross.as_posix()}',
                  '-DANDROID_ABI=arm64-v8a', '-DANDROID_PLATFORM=android-29',
                  f'-DCMAKE_C_FLAGS=-ffile-prefix-map={SRC.as_posix()}/=']   # (check_release_binary.py: no folder of this computer)
    ROOT.mkdir(parents=True, exist_ok=True)
    if not SRC.exists():
        run('git', 'clone', '--depth', '1', '--branch', TAG, 'https://github.com/xiph/opus.git', SRC)
    rev = subprocess.check_output(['git', '-C', SRC, 'rev-parse', 'HEAD'], text=True).strip()
    if rev != REV:
        raise SystemExit(f'Expected libopus {TAG} ({REV}), got {rev}')
    run('cmake', '-S', SRC, '-B', build, *config, '-DCMAKE_BUILD_TYPE=Release',
        '-DCMAKE_POSITION_INDEPENDENT_CODE=ON', '-DCMAKE_INSTALL_LIBDIR=lib',
        '-DOPUS_BUILD_SHARED_LIBRARY=OFF', '-DBUILD_SHARED_LIBS=OFF',
        '-DOPUS_BUILD_PROGRAMS=OFF', '-DOPUS_BUILD_TESTING=OFF', '-DBUILD_TESTING=OFF',
        '-DOPUS_DEEP_PLC=OFF', '-DOPUS_DRED=OFF', '-DOPUS_OSCE=OFF')
    run('cmake', '--build', build, '--parallel', '--config', 'Release')
    run('cmake', '--install', build, '--config', 'Release', '--prefix', out)
    for path in [out / 'include' / 'opus' / 'opus.h',
                 out / 'lib' / ('opus.lib' if target == 'pc' else 'libopus.a')]:
        if not path.is_file():
            raise SystemExit(f'Install check failed for {path}')
    print('Built libopus for', target, 'in', out)


if __name__ == '__main__':
    main()
