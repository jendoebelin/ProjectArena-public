"""Self-test for the usage watch (2026-12-16; class Usage and ServerAlerts): the day's peaks online, in rooms and in the
lobby, the players and the bytes sent (counted where the relay sends), the day's journal line at UTC midnight, the
record surviving a restart, the levels (WATCH, ACT, the one-day ACT at 180, the days in a row, a missing day), one
message per change of level and one "back to normal", never a player's name or an address in a message, and the
webhook file and its queue (tools/deploy_relay.py's server-alerts= line too).
A fake clock and a fake Discord (no network: nothing is ever sent anywhere).
Usage: python test_relay_usage.py"""
import calendar
import json
import os
import shutil
import struct
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import projectarena_relay as R  # noqa: E402

fails = passed = 0
HOOK = 'https://discord.com/api/webhooks/123456789012345678/SeCrEtToKeN_abc-XYZ0123456789'
NAMES = ('ALICEPLAYS', 'BOBTHROWS', 'CAROLCATCHES')


def check(cond, msg):
    global fails, passed
    print(('  ok   ' if cond else '  FAIL ') + msg)
    fails += 0 if cond else 1
    passed += 1 if cond else 0


def at(day, hour=12):
    """a UTC day ('2026-12-16') and hour as the wall clock's seconds"""
    y, m, d = map(int, day.split('-'))
    return calendar.timegm((y, m, d, hour, 0, 0))


class Clock:
    def __init__(self, t):
        self.t = t

    def __call__(self):
        return self.t


class FakeTransport:
    def __init__(self):
        self.sent = []

    def sendto(self, data, addr):
        self.sent.append((data, addr))


class FakeAlerts:
    def __init__(self):
        self.posts = []

    def post(self, text):
        self.posts.append(text)


class FakeDiscord:
    def __init__(self):
        self.calls, self.script = [], []

    def __call__(self, method, url, body=None):
        self.calls.append((method, url, body))
        if self.script:
            return self.script.pop(0)
        return 200, {'id': str(len(self.calls))}, {}


def relay_with(n, rooms=0, lobby=0, mono=1000.0):
    """a relay with n players connected: the first `rooms` in rooms (INPUT just now), the next `lobby` spectating"""
    r = R.Relay(200, log=lambda m: None)
    for i in range(n):
        c = R.Client(('192.0.2.%d' % (i % 250 + 1), 40000 + i), r.alloc_vip(), 10, NAMES[i % len(NAMES)] + str(i))
        if i < rooms:
            c.room_t = mono - 1.0
        elif i < rooms + lobby:
            c.spect_t = mono - 1.0
        r.by_addr[c.addr] = c
        r.by_vip[c.vip] = c
    return r


def test_bytes():
    print('bytes counted where the relay sends, and rooms / lobby from the game\'s packets')
    r = R.Relay(10, log=lambda m: None)
    tr = FakeTransport()
    r.connection_made(tr)
    name = b'ALICEPLAYS'.ljust(16, b'\0')
    for a in (('192.0.2.1', 1), ('192.0.2.2', 2)):
        r.datagram_received(struct.pack('<IB', R.MAGIC, R.HELLO) + b'\0' * 16 + bytes([10]) + name, a)
    check(r.bytes_out == sum(len(d) for d, _ in tr.sent), 'WELCOMEs counted (%d bytes)' % r.bytes_out)
    a, b = r.by_addr[('192.0.2.1', 1)], r.by_addr[('192.0.2.2', 2)]
    before = len(tr.sent)
    for kind in (R.GAME_INPUT, R.GAME_SPECTATE):
        payload = struct.pack('<I', R.GAME_MAGIC) + bytes([10, kind]) + b'\0' * 100
        src = a if kind == R.GAME_INPUT else b
        dst = b if kind == R.GAME_INPUT else a
        r.datagram_received(struct.pack('<IB', R.MAGIC, R.SEND) + src.token + struct.pack('<I', dst.vip) + payload, src.addr)
    check(len(tr.sent) == before + 2, 'two game packets forwarded')
    check(r.bytes_out == sum(len(d) for d, _ in tr.sent), 'forwarded bytes counted too (every byte sent: %d)' % r.bytes_out)
    check(a.room_t > 0 and a.spect_t < 0, 'an INPUT marks its sender in a room')
    check(b.spect_t > 0 and b.room_t < 0, 'a SPECTATE marks its sender in the lobby')
    s = R.Sounds.__new__(R.Sounds)
    s.bytes_out = 1234
    r.sounds = s
    u = R.Usage(os.path.join(tempfile.mkdtemp(), 'usage.json'), lambda m: None, None, Clock(at('2026-12-16')))
    u.tick(r)
    check(u.today['bytes'] == r.bytes_out + 1234, 'the day\'s bytes: the relay\'s and SOUND STUDIO\'s')
    check((u.today['online'], u.today['rooms'], u.today['lobby']) == (2, 1, 1), 'peaks: 2 online, 1 in a room, 1 in the lobby')
    r.bytes_out += 500
    u.tick(r)
    check(u.today['bytes'] == r.bytes_out + 1234, 'the next tick adds only what was sent since')
    shutil.rmtree(os.path.dirname(u.path), ignore_errors=True)


def test_day(folder):
    print('a day: peaks, players, the journal line at UTC midnight, a restart mid-day')
    path = os.path.join(folder, 'usage.json')
    log, clock = [], Clock(at('2026-12-16', 9))
    u = R.Usage(path, log.append, None, clock)
    u.tick(relay_with(5, rooms=3, lobby=1), mono=1000.0)
    clock.t += 3600
    r = relay_with(7, rooms=5, lobby=2)
    r.bytes_out = 600 * 10 ** 6
    u.tick(r, mono=1000.0)
    clock.t += 3600
    u.tick(relay_with(2), mono=1000.0)    # (fewer later: the peaks stay)
    check((u.today['online'], u.today['rooms'], u.today['lobby']) == (7, 5, 2), 'the peaks kept: 7 online, 5 in rooms, 2 in the lobby')
    check(len(u.names) == 7, 'players: 7 different names')
    with open(path, encoding='utf-8') as f:
        raw = f.read()
    check(os.path.exists(path) and not any(n in raw for n in NAMES), 'usage.json written, no name in it (salted hashes)')
    # a restart the same day: the record goes on (the new relay's byte counter starts at 0)
    u2 = R.Usage(path, log.append, None, clock)
    r2 = relay_with(3)
    r2.by_addr = {k: v for k, v in list(r.by_addr.items())[:3]}   # (three of the same players again)
    r2.bytes_out = 600 * 10 ** 6
    clock.t += 3600
    u2.tick(r2, mono=1000.0)
    check(u2.today['online'] == 7 and u2.record()['players'] == 7, 'after a restart: today\'s peaks and players go on (no one twice)')
    raw2 = open(path, encoding='utf-8').read()
    check('salt' not in raw2 and '"names"' not in raw2, 'usage.json keeps no salt and no name hashes (the 0.3.32 review)')
    check(u2.today['bytes'] == 1200 * 10 ** 6, 'after a restart: the bytes add up (1.2 GB)')
    clock.t = at('2026-12-17', 0) + 30   # midnight UTC
    u2.tick(relay_with(1), mono=1000.0)
    line = [m for m in log if m.startswith('usage 2026-12-16')]
    check(len(line) == 1, 'one journal line for the day: %s' % (line[0] if line else '-'))
    check(line and 'peak 7 online (5 in rooms, 2 in the lobby), 7 players, 1.2 GB out' in line[0], 'the line\'s figures')
    check(line and 'month so far 1.2 GB, pace 2.3 GB of 10 TB' in line[0], 'the month so far and its pace (1.2 GB / 16 days * 31)')
    check(u2.days[-1]['day'] == '2026-12-16' and u2.today['day'] == '2026-12-17', 'the day kept, a new one begun')
    check('names' not in u2.days[-1] and 'salt' not in u2.days[-1], 'a closed day keeps the count only, no hashes')
    # the relay down over midnight: the old day is closed at the next start
    clock.t = at('2026-12-19', 8)
    u3 = R.Usage(path, log.append, None, clock)
    u3.tick(relay_with(1), mono=1000.0)
    check([d['day'] for d in u3.days] == ['2026-12-16', '2026-12-17'] and u3.today['day'] == '2026-12-19',
          'down over midnight: the last day closed at the next start')


def days_of(figures, start='2026-12-01', bytes_per_day=10 ** 9):
    """closed days from (online, lobby) pairs, one a day from start"""
    y, m, d = map(int, start.split('-'))
    out = []
    for i, (online, lobby) in enumerate(figures):
        out.append({'day': '%04d-%02d-%02d' % (y, m, d + i), 'online': online, 'rooms': online - lobby, 'lobby': lobby,
                    'players': online * 3, 'bytes': bytes_per_day})
    return out


def test_levels():
    print('the levels')
    L = R.usage_level
    check(L(days_of([(60, 0), (60, 0)]))[0] == 'normal', '50+ online two days: not yet')
    check(L(days_of([(60, 0), (60, 0), (60, 0)])) == ('watch', ('online', 50, 3)), '50+ online three days in a row: WATCH')
    check(L(days_of([(60, 0), (60, 0), (20, 0), (60, 0)]))[0] == 'normal', 'a quiet day between: the run starts again')
    gap = days_of([(60, 0), (60, 0), (60, 0)])
    gap[1]['day'] = '2026-11-30'
    gap.sort(key=lambda r: r['day'])
    check(L(gap)[0] == 'normal', 'a day missing (the relay down): not in a row')
    check(L(days_of([(30, 25)] * 3)) == ('watch', ('lobby', 25, 3)), '25 in the lobby three days: WATCH')
    check(L(days_of([(120, 0)] * 2)) == ('act', ('online', 100, 2)), '100+ online two days: ACT')
    check(L(days_of([(120, 0)]))[0] == 'normal', '100+ online one day: not yet')
    check(L(days_of([(50, 40)] * 2)) == ('act', ('lobby', 40, 2)), '40 in the lobby two days: ACT')
    check(L(days_of([(185, 0)])) == ('act', ('online', 180, 1)), '180 online once: ACT at once')
    # pace: 250 GB a day in a 31-day month = 7.75 TB; 300 GB = 9.3 TB
    check(L(days_of([(5, 0)] * 3, bytes_per_day=250 * 10 ** 9)) == ('watch', ('pace', 6.0, 3)), 'a 7.8 TB pace three days: WATCH')
    check(L(days_of([(5, 0)] * 2, bytes_per_day=300 * 10 ** 9)) == ('act', ('pace', 8.5, 2)), 'a 9.3 TB pace two days: ACT')
    check(L(days_of([(5, 0)] * 3, bytes_per_day=100 * 10 ** 9))[0] == 'normal', 'a 3.1 TB pace: normal')
    so_far, pace = R.usage_month(days_of([(5, 0)] * 2, start='2027-02-01', bytes_per_day=10 ** 12), 1)
    check(so_far == 2 * 10 ** 12 and abs(pace - 28.0) < 1e-9, 'pace: so far / days elapsed * the month\'s days (February: 28)')


def test_messages(folder):
    print('one message per change of level, back to normal, no names or addresses')
    path = os.path.join(folder, 'usage.json')
    log, clock, alerts = [], Clock(at('2026-12-01', 20)), FakeAlerts()
    u = R.Usage(path, log.append, alerts, clock)
    plan = [60, 60, 60, 60, 120, 120, 130, 60, 10]   # peak online each day
    levels = []
    for i, n in enumerate(plan):
        clock.t = at('2026-12-%02d' % (i + 1), 20)
        u.saved = -1e9                       # (the mid-day look at the levels on every tick here)
        u.tick(relay_with(n, rooms=n), mono=1000.0)
        clock.t = at('2026-12-%02d' % (i + 2), 0) + 10
        u.tick(relay_with(0), mono=1000.0)   # the day closes
        levels.append(u.level)
    check(levels == ['normal', 'normal', 'watch', 'watch', 'watch', 'act', 'act', 'watch', 'normal'],
          'levels by day: %s' % levels)
    check(len(alerts.posts) == 4, 'four messages for four changes (WATCH, ACT, WATCH, normal): %d' % len(alerts.posts))
    heads = [p.split('\n')[0] for p in alerts.posts]
    check('WATCH' in heads[0] and 'peak players online at 50 or more for 3 days in a row' in heads[0], heads[0])
    check('ACT' in heads[1] and 'at 100 or more for 2 days in a row' in heads[1], heads[1])
    check('WATCH' in heads[2], 'down to WATCH after the ACT days: ' + heads[2])
    check('back to normal' in heads[-1], 'back to normal: ' + heads[-1])
    check(all('Last days:' in p and 'TB' in p for p in alerts.posts), 'each message has the last days\' figures and the pace')
    check('Oracle budget alert' in alerts.posts[0] and 'max-clients' in alerts.posts[1], 'the first steps (CONTINGENCY.md)')
    every = '\n'.join(alerts.posts)
    check(not any(n in every for n in NAMES) and '192.0.2.' not in every, 'no player\'s name, no address in any message')
    check(all(len(p) < 1900 for p in alerts.posts), 'each message fits Discord (under 1900 characters)')
    # 180 online in an evening: ACT at once, the same day
    log2, clock2, alerts2 = [], Clock(at('2026-12-20', 19)), FakeAlerts()
    u2 = R.Usage(os.path.join(folder, 'usage2.json'), log2.append, alerts2, clock2)
    u2.tick(relay_with(185, rooms=185), mono=1000.0)
    check(u2.level == 'act' and len(alerts2.posts) == 1 and 'today' in alerts2.posts[0], '185 online: ACT at once, the same evening')
    clock2.t += 7200
    u2.saved = -1e9
    u2.tick(relay_with(20), mono=1000.0)
    check(len(alerts2.posts) == 1, 'fewer later that evening: no second message (down waits for the day\'s end)')
    clock2.t = at('2026-12-21', 0) + 10
    u2.tick(relay_with(0), mono=1000.0)
    check(u2.level == 'act' and len(alerts2.posts) == 1, 'the day closes with 185: still ACT, no new message')
    # the level survives a restart: no second message for the same level
    u3 = R.Usage(os.path.join(folder, 'usage2.json'), log2.append, alerts2, clock2)
    check(u3.level == 'act', 'the level kept across a restart (no repeat message)')
    with open(os.path.join(folder, 'usage2.json'), encoding='utf-8') as f:
        check(json.load(f)['level'] == 'act', 'usage.json holds the level')


def test_server_alerts(folder):
    print('#server-alerts: the webhook file, the queue, Discord failing')
    hook_file = os.path.join(folder, 'server_alerts.cfg')
    d, log = FakeDiscord(), []
    a = R.ServerAlerts(hook_file, log.append, http=d)
    a.post('one')
    a.step(0.0)
    check(d.calls == [] and a.queue == ['one'], 'no webhook file: nothing sent, the message waits')
    with open(hook_file, 'w', encoding='utf-8') as f:
        f.write('live-arenas=%s\n' % HOOK)
    a.checked = -1e9
    a.step(100.0)
    check(d.calls == [], 'a live-arenas= line is not this channel\'s: not used')
    with open(hook_file, 'w', encoding='utf-8') as f:
        f.write('server-alerts=%s\n' % HOOK)
    os.utime(hook_file, (1, 1))
    a.checked = -1e9
    a.step(200.0)
    check(len(d.calls) == 1 and d.calls[0][2]['content'] == 'one' and a.queue == [], 'the server-alerts= line: posted, done')
    check(d.calls[0][2]['allowed_mentions'] == {'parse': []}, 'no mentions')
    d.script = [(429, {'retry_after': 30}, {})]
    a.post('two')
    a.step(201.0)
    check(a.queue == ['two'] and a.hold_until >= 231.0, '429: held for retry_after, the message kept')
    a.step(210.0)
    check(len(d.calls) == 2, 'held: nothing sent meanwhile')
    b = R.ServerAlerts(hook_file, log.append, http=d)   # a restart while it waits
    check(b.queue == ['two'], 'the waiting message survives a restart (server_alerts_state.json)')
    b.step(300.0)
    check(len(d.calls) == 3 and b.queue == [], 'sent after the restart')
    if os.name != 'nt':
        check(os.stat(b.state_path).st_mode & 0o777 == 0o600, 'the state file is mode 600')
    every = '\n'.join(log)
    check(HOOK not in every and HOOK.rsplit('/', 1)[-1] not in every, 'the webhook\'s address never in the log')
    check(any(m.startswith('server-alerts: ON') for m in log), 'the log says server-alerts: ON')
    # tools/deploy_relay.py reads the server-alerts= line
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'tools'))
    import deploy_relay as D
    p = os.path.join(folder, 'discord.local.cfg')
    with open(p, 'w', encoding='utf-8') as f:
        f.write('live-arenas=https://discord.com/api/webhooks/1/other\nserver-alerts=%s\n' % HOOK)
    check(D.match_alerts_hook([p], keys=('server-alerts',)) == HOOK, 'deploy_relay: the server-alerts= line read')
    check(D.match_alerts_hook([p]) != HOOK, 'deploy_relay: live-arenas still reads its own line')


def main():
    folder = tempfile.mkdtemp()
    try:
        test_bytes()
        for name, t in (('a', test_day), ('b', test_messages), ('c', test_server_alerts)):
            os.mkdir(os.path.join(folder, name))
            if t is test_day:
                test_day(os.path.join(folder, name))
                test_levels()
            else:
                t(os.path.join(folder, name))
    finally:
        shutil.rmtree(folder, ignore_errors=True)
    print('%d passed, %d failed' % (passed, fails))
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
