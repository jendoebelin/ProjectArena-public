"""Builds and runs the arena room test against a private relay on 127.0.0.1:47781 (always stopped afterwards).
Usage: python -I tools/run_room_test.py [-v] [--only replays]   (--only: that section alone, with its own rooms)

One at a time on this computer (the PICO session's finding, 2026-11-28: two runs started together, one relay couldn't
bind 47781 and both runs' players joined the other's relay: false failures in both): a run holds TCP 127.0.0.1:47819
from start to end and waits up to 20 minutes for another run to let go of it. A relay that never starts listening
fails the run as "port in use", not as the game's failures. (Runs from before this guard don't hold 47819.)"""
import os
import socket
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
b = subprocess.run(['cmd.exe', '/c', os.path.join(ROOT, 'tools', 'run_room_test.bat')], capture_output=True, text=True)
if b.returncode:
    print(b.stdout[-3000:], b.stderr[-2000:])
    sys.exit('build failed')
guard = socket.socket(socket.AF_INET, socket.SOCK_STREAM)   # (this run's turn: held until the process ends)
if hasattr(socket, 'SO_EXCLUSIVEADDRUSE'):
    guard.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
waited = 0
while True:
    try:
        guard.bind(('127.0.0.1', 47819))
        guard.listen(1)
        break
    except OSError:
        if waited == 0:
            print('  (another room test is running on this computer: waiting for it)', flush=True)
        if waited >= 1200:
            sys.exit('port in use: another room test held 127.0.0.1:47819 for 20 minutes')
        time.sleep(5)
        waited += 5
stats_db = os.path.join(ROOT, 'build', 'tests', 'room_test_stats.db')   # a fresh statistics table each run
if os.path.exists(stats_db):
    os.remove(stats_db)
latest = os.path.join(ROOT, 'build', 'tests', 'latest_version.txt')   # the relay announces a current release
with open(latest, 'w') as f:
    f.write('9.9.9')
relay_log = os.path.join(ROOT, 'build', 'tests', 'room_test_relay.log')
relay = subprocess.Popen([sys.executable, '-I', os.path.join(ROOT, 'server', 'projectarena_relay.py'), '--port', '47781',
                          '--bind', '127.0.0.1', '--latest', latest,
                          '--stats', os.path.join(ROOT, 'build', 'tests', 'room_test_stats.db'),
                          '--crowd', '127.0.0.1:47782'] + os.environ.get('PA_ROOM_RELAY_ARGS', '').split(),   # (more options for the test's relay)
                         stdout=open(relay_log, 'w'), stderr=subprocess.STDOUT)
try:
    listening = False   # (its 'listening on UDP' line, flushed as it binds; or it stops, the port taken)
    for _ in range(100):
        time.sleep(0.1)
        listening = 'relay listening on UDP' in open(relay_log, errors='replace').read()
        if listening or relay.poll() is not None:
            break
    if not listening:
        sys.exit('port in use: the room test\'s relay didn\'t start listening on 127.0.0.1:47781 (another program has it?)')
    time.sleep(0.5)
    env = dict(os.environ)
    if '-v' not in sys.argv:
        env['PROJECTARENA_QUIET'] = '1'
    if '--only' in sys.argv:
        env['PA_ROOM_ONLY'] = sys.argv[sys.argv.index('--only') + 1]
    r = subprocess.run([os.path.join(ROOT, 'build', 'tests', 'test_rooms.exe')], env=env, timeout=480)
    code = r.returncode
finally:
    relay.kill()
    relay.wait()
joins = [l for l in open(relay_log).read().splitlines() if ' join ' in l]
ok = bool(joins) and all(' 0.3.11 v' in l for l in joins)   # the game's own version, from its HELLO
print('  ok   ' if ok else '  FAIL ', 'the relay logs each game\'s version (%d joins)' % len(joins))
sys.exit(code or (0 if ok else 1))
