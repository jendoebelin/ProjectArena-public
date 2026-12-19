"""Self-test for #match-alerts (the community Discord server's channel showing The Crowd's live arenas; class
MatchAlerts): what the status message and the alert say (only what The Crowd shows), the edits' rate limit, the alert
when the first arena opens, the old alerts deleted once the server is empty, the message ids kept across a restart, no
webhook = nothing, Discord failing or saying 429 never breaking the relay, and the webhook's address never in the log.
A fake Discord (no network: nothing is ever sent anywhere).
Usage: python test_relay_match_alerts.py"""
import os
import shutil
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import projectarena_relay as R  # noqa: E402

fails = passed = 0
HOOK = 'https://discord.com/api/webhooks/123456789012345678/SeCrEtToKeN_abc-XYZ0123456789'
HOOK2 = 'https://discord.com/api/webhooks/999999999999999999/AnOtHeRtOkEn_987'


def check(cond, msg):
    global fails, passed
    print(('  ok   ' if cond else '  FAIL ') + msg)
    fails += 0 if cond else 1
    passed += 1 if cond else 0


class FakeDiscord:
    """a webhook's messages: POST ?wait=true makes one (its id back), PATCH edits, DELETE deletes; scripted failures"""
    def __init__(self):
        self.calls, self.msgs, self.next_id, self.script = [], {}, 1000, []
        self.delay = 0.0

    def __call__(self, method, url, body=None):
        self.calls.append((method, url, body))
        if self.delay:
            time.sleep(self.delay)
        if self.script:
            r = self.script.pop(0)
            if isinstance(r, Exception):
                raise r
            return r
        if method == 'POST':
            self.next_id += 1
            self.msgs[str(self.next_id)] = body
            return 200, {'id': str(self.next_id)}, {}
        mid = url.rsplit('/', 1)[-1]
        if mid not in self.msgs:
            return 404, {'message': 'Unknown Message', 'code': 10008}, {}
        if method == 'PATCH':
            self.msgs[mid] = body
            return 200, {'id': mid}, {}
        if method == 'DELETE':
            del self.msgs[mid]
            return 204, None, {}
        return 405, None, {}

    def methods(self):
        return [c[0] for c in self.calls]


class FakeMatch:
    def __init__(self, info):
        self.info = info


class FakeCrowd:
    def __init__(self, *infos):
        self.matches = {k: FakeMatch(i) for k, i in enumerate(infos)}


class FakeRelay:
    def __init__(self, online):
        self.by_addr = {('10.0.0.%d' % k, 5000 + k): object() for k in range(online)}
        self.bans = None


def one_on_one(host='ROWAN', a='ROWAN', b='TESSA', st=2, **kw):
    i = {'id': 'abcd1234', 'host': host, 'st': st, 's': [3, 1, 0, 0], 'adv': True, 'bot': False, 'clock': 41.5,
         'hotdog': False, 'free': False, 'kg': False, 'rt': False,
         'p': [{'n': a, 'nat': 44, 'c': '#1ab3ff', 'm': {'throws': 77, 'on': 55, 'hits': 12, 'blocks': 9, 'faced': 30,
                                                         'catches': 4, 'strikes': 2, 'top': 63},
                'car': {'matches': 321, 'wins': 222, 'throws': 9999, 'on': 7777, 'blocks': 555, 'faced': 666, 'top': 71}},
               {'n': b, 'nat': 33, 'c': '#ff6a1a'}]}
    i.update(kw)
    return i


def four(room=2, tm=1, names=('AA', 'BB', 'CC', 'DD'), st=2):
    return {'id': 'ffff0000', 'host': names[0], 'st': st, 's': [0, 0, 0, 0], 'adv': False, 'bot': False, 'clock': 0,
            'np': 4, 'room': room, 'tm': tm, 'one': 0, 'p': [{'n': n, 'nat': 1, 'c': '#00ff00', 'team': k % 2, 'pts': 5,
                                                              'hp': 3, 'out': False} for k, n in enumerate(names)]}


def make(folder, hook=HOOK, log=None):
    path = os.path.join(folder, 'match_alerts.cfg')
    if hook is not None:
        with open(path, 'w', encoding='utf-8') as f:
            f.write(hook + '\n')
    d = FakeDiscord()
    a = R.MatchAlerts(path, (log.append if log is not None else (lambda m: None)), http=d)
    return a, d


def test_view():
    print('what it shows')
    # (ROWAN: a host from 0.3.32, the rules tail; SOLO: an older host, no room said)
    new = one_on_one(room=0, rtw=2, eff=3, tsec=120, rnd=2, kg=True)
    crowd = FakeCrowd(new, None, four(3, 128 | 1), one_on_one('SOLO', 'SOLO', 'BOT', st=0, bot=True, hotdog=True))
    v = R.alerts_view(crowd, FakeRelay(7))
    check(len(v['arenas']) == 3, 'only arenas The Crowd lists (one with nothing to show yet is left out)')
    check(set(v) == {'arenas'}, 'no count of everyone connected (people in menus)')
    check(all(set(a) == {'id', 'host', 'room', 'rules', 'players', 'on'} for a in v['arenas']),
          'per arena only the host, room, rules, players, whether a match is on, and The Crowd\'s id for it (its alert\'s)')
    a = next(a for a in v['arenas'] if a['host'] == 'ROWAN')
    check(a['players'] == ['ROWAN', 'TESSA'] and a['on'] and a['room'] == 'THE SQUARE',
          'a 0.3.32 host: both players, match on, THE SQUARE')
    check(a['rules'] == ['BEST OF 3', 'ROUND 2', '2 MIN ROUNDS', 'SHIELDS', 'KNUCKLE GUARDS', 'HARDER EFFORT'],
          'its rules in the game\'s words: %s' % ' · '.join(a['rules']))
    d = R.alerts_view(FakeCrowd(one_on_one(room=1, adv=False, tsec=300, eff=2, hotdog=True)), FakeRelay(2))['arenas'][0]
    check(d['room'] == 'THE DIAMOND' and d['rules'] == ['TIMED MATCH · 5 MIN', 'HOTDOG: NO SHIELDS', 'NO KNUCKLE GUARDS'],
          'THE DIAMOND, a timed match, HOTDOG (STANDARD effort says nothing): %s' % ' · '.join(d['rules']))
    b = next(a for a in v['arenas'] if a['room'] == 'FIREBALL BLITZ')
    check(b['rules'][0] == '2 V 2' and b['players'] == ['AA', 'BB', 'CC', 'DD'], 'FIREBALL BLITZ in teams: all four')
    c = next(a for a in v['arenas'] if a['host'] == 'SOLO')
    check(c['room'] is None, 'a host before 0.3.32: no room name at all')
    check(c['players'] == ['SOLO'] and not c['on'] and 'PLAYING THE BOT' in c['rules'] and 'HOTDOG: NO SHIELDS' in c['rules']
          and 'ROUNDS' in c['rules'], 'against the bot: the bot is no player; waiting; ROUNDS (how many not said); HOTDOG')
    v2 = R.alerts_view(FakeCrowd(four(2, 0), four(3, 1)), FakeRelay(4))
    check(sorted(a['rules'][0] for a in v2['arenas']) == ['FREE-FOR-ALL', 'FREE-FOR-ALL'],
          'FOUR CORNERS free-for-all; an old host\'s FIREBALL BLITZ TEAMS setting (no 128) is free-for-all too')
    text = R.alerts_status(v) + R.alerts_alert(v)
    for leak in ('77', '9999', '7777', '321', '#1ab3ff', '10.0.0', 'abcd1234', '41', 'ONE-ON-ONE'):
        check(leak not in text, 'nothing else in the messages: no %s' % leak)
    check("**THE SQUARE** · ROWAN'S ARENA" in text and "**SOLO'S ARENA**" in text and 'FIREBALL BLITZ' in text
          and '**7** playing in 3 arenas' in text, 'the status names the rooms and counts the players in the arenas')
    blocked = R.alerts_view(FakeCrowd(one_on_one('KKKLAN', 'KKKLAN', 'TESSA')), FakeRelay(2))
    check(blocked['arenas'][0]['host'] == 'PLAYER' and blocked['arenas'][0]['players'] == ['PLAYER', 'TESSA'],
          'a blocked name shows as PLAYER')
    check(R.alerts_status(R.alerts_view(FakeCrowd(), FakeRelay(0))) == 'No one is playing right now.',
          'nobody: "No one is playing right now."')
    check(R.alerts_status(R.alerts_view(FakeCrowd(), FakeRelay(5))) == 'No one is playing right now.',
          'people online in the menus but no arena: still "No one is playing right now."')
    al = R.alerts_alert(R.alerts_view(FakeCrowd(new), FakeRelay(2)))
    check(al.startswith('**ROWAN** vs **TESSA** is live in THE SQUARE: BEST OF 3 · ROUND 2'),
          'the alert names the live match, its room and rules')
    check(R.alerts_alert(v).startswith('**AA**, **BB**, **CC** & **DD** are playing FIREBALL BLITZ: 2 V 2'),
          'four players: the four, the room and its teams')
    w = R.alerts_alert(R.alerts_view(FakeCrowd(one_on_one('MOJO', 'MOJO', 'OPEN', st=0, room=0, rtw=2, kg=True)),
                                     FakeRelay(1)))
    check(w.startswith('**MOJO** opened THE SQUARE: BEST OF 3 · SHIELDS · KNUCKLE GUARDS'),
          'a host waiting: "MOJO opened THE SQUARE: ..."')
    o = R.alerts_alert(R.alerts_view(FakeCrowd(one_on_one('OLD', 'OLD', 'OPEN', st=0)), FakeRelay(1)))
    check(o.startswith('**OLD** opened an arena: ROUNDS'), 'an older host: "opened an arena"')
    many = R.alerts_view(FakeCrowd(*[one_on_one('H%02d' % k, 'H%02d' % k, 'X') for k in range(20)]), FakeRelay(40))
    check('and 5 more' in R.alerts_status(many) and len(R.alerts_status(many)) < 4096,
          'many arenas: the first %d and "and N more" (within Discord\'s limit)' % R.ALERTS_MAX_ARENAS)


def test_parse():
    print('the relay reads the rules from LIVE')
    import struct

    class C:
        vip, name, tank, key, masked = 0x0A000001, 'MOJO', (0, 0), None, False

    class Rel:
        player_stats, by_vip, bans = None, {}, None
    crowd = R.Crowd(Rel(), lambda m: None)
    body = bytearray(82)
    body[0] = 0
    body[13] = 1 | 16                           # ROUNDS, knuckle guards
    body[16:20] = b'MOJO'
    body[32:36] = b'OPEN'
    crowd.live(C(), bytes(body), 1.0)
    i = crowd.matches[C.vip].info
    check('room' not in i and 'rtw' not in i, 'an 82-byte LIVE (before 0.3.32): no room, no rounds to win')
    body += bytes([2, 1, 3, 1]) + struct.pack('<H', 150)
    crowd.live(C(), bytes(body), 2.0)
    i = crowd.matches[C.vip].info
    check((i.get('room'), i.get('rtw'), i.get('eff'), i.get('tsec'), i.get('np')) == (1, 3, 1, 150, None),
          'the 0.3.32 tail: THE DIAMOND, first to 3, LESSER, 2:30 rounds (and still a two-player match)')
    a = R.alerts_view(crowd, Rel())['arenas'][0]
    check(a['room'] == 'THE DIAMOND' and a['rules'][:2] == ['BEST OF 5', '2 MIN ROUNDS'] and 'LESSER EFFORT' in a['rules'],
          'shown: %s · %s' % (a['room'], ' · '.join(a['rules'])))


def test_flow(folder):
    print('the status message and the alerts')
    log = []
    a, d = make(folder, log=log)
    empty = R.alerts_view(FakeCrowd(), FakeRelay(0))
    live = R.alerts_view(FakeCrowd(one_on_one()), FakeRelay(2))
    t = 1000.0
    a.update(empty)
    a.step(t)
    check(d.methods() == ['POST'] and d.msgs[a.status_id]['embeds'][0]['description'] == 'No one is playing right now.'
          and d.msgs[a.status_id]['embeds'][0]['title'] == 'Live arenas' and d.msgs[a.status_id]['embeds'][0]['url'] == R.CROWD_URL,
          'first: the status message posted ("No one is playing right now.")')
    check(d.calls[0][1].endswith('?wait=true'), 'posted with ?wait=true (Discord answers the id)')
    check(d.calls[0][2]['allowed_mentions'] == {'parse': []}, 'no mentions (nobody pinged by a name)')
    a.step(t + 30)
    check(len(d.calls) == 1, 'nothing changed: no edit')
    a.update(live)
    a.step(t + 31)
    check(d.methods()[1:] == ['POST', 'PATCH'], 'nobody -> someone: a NEW alert, and the status edited in place')
    first = list(a.alerts)
    check(len(first) == 1 and 'ROWAN' in d.msgs[first[0]]['content'] and a.alerts[first[0]] == 'abcd1234',
          'the alert names them, and is kept with its arena')
    two = R.alerts_view(FakeCrowd(one_on_one(), four()), FakeRelay(6))
    a.update(two)
    a.step(t + 35)
    check(d.methods()[3:] == ['POST'] and len(a.alerts) == 2 and 'FOUR CORNERS' in d.msgs[list(a.alerts)[1]]['content'],
          'a second arena opens: its own alert (its room and rules), at once')
    check(len(d.calls) == 4, 'the status: not yet (at most one edit every %d s)' % R.ALERTS_EDIT_EVERY)
    a.step(t + 31 + R.ALERTS_EDIT_EVERY)
    check(d.methods()[4:] == ['PATCH'], 'then edited')
    check('FOUR CORNERS' in d.msgs[a.status_id]['embeds'][0]['description'], 'the status lists both arenas')
    a.step(t + 60)
    check(len(d.calls) == 5, 'nothing new: no more alerts for arenas already announced')
    n = len(d.calls)
    a.update(R.alerts_view(FakeCrowd(four()), FakeRelay(4)))
    a.step(t + 70)
    check(d.methods()[n:n + 1] == ['DELETE'] and first[0] not in d.msgs and list(a.alerts.values()) == ['ffff0000'],
          "ROWAN's arena closed: its alert deleted at once (the owner, 2026-12-16); FOUR CORNERS' stays")
    n = len(d.calls)
    a.update(empty)
    a.step(t + 100)
    check(d.methods()[n:] == ['DELETE', 'PATCH'] and not a.alerts, 'everyone left: the last alert deleted, the status says so')
    check(list(d.msgs) == [a.status_id], 'one message left in the channel: the status')
    a.update(live)
    a.step(t + 1000)
    check(len(a.alerts) == 1 and len(d.msgs) == 2, 'the next time someone hosts: a new alert')
    caps = R.MatchAlerts(a.path, lambda m: None, http=d, state_path=a.state_path + '.caps')
    many = [one_on_one(host='H%d' % k, a='H%d' % k, id='%08d' % k) for k in range(R.ALERTS_MAX_UP + 3)]
    caps.update(R.alerts_view(FakeCrowd(*many), FakeRelay(30)))
    for k in range(R.ALERTS_MAX_UP + 5):
        caps.step(t + 2000 + k)
    check(len(caps.alerts) == R.ALERTS_MAX_UP, 'at most %d alerts up at once' % R.ALERTS_MAX_UP)
    check(all(c[1].startswith(HOOK) for c in d.calls), 'every request to the webhook (and nowhere else)')
    return a, d, log


def test_restart(folder, a, d):
    print('a restart')
    b = R.MatchAlerts(a.path, lambda m: None, http=d)
    check(b.status_id == a.status_id and b.alerts == a.alerts, 'the ids read back from match_alerts_state.json')
    n = len(d.calls)
    b.update(R.alerts_view(FakeCrowd(one_on_one()), FakeRelay(2)))
    b.step(5000.0)
    check(d.methods()[n:] == ['PATCH'] and d.calls[n][1].endswith('/messages/' + a.status_id),
          'it edits the same status message (no new one), and posts no second alert for the same session')
    d.msgs.pop(b.status_id)                     # (someone deleted the status message in Discord)
    b.update(R.alerts_view(FakeCrowd(), FakeRelay(0)))
    b.step(5100.0)
    check(d.methods()[n + 1:] == ['DELETE', 'PATCH', 'POST'] and b.status_id in d.msgs and not b.alerts,
          'the arena closed: its alert deleted; the status deleted in Discord: a new one')
    c = R.MatchAlerts(a.path, lambda m: None, http=d)
    check(c.status_id == b.status_id, 'the new id kept')
    with open(a.path, 'w') as f:
        f.write('match-alerts=' + HOOK2 + '\n')   # (a match-alerts= line, as in discord.local.cfg, works too)
    log = []
    c.log = log.append
    c.update(R.alerts_view(FakeCrowd(), FakeRelay(0)))
    m = len(d.calls)
    c.step(9000.0)
    check(d.calls[m][0] == 'POST' and d.calls[m][1].startswith(HOOK2) and c.status_id != b.status_id,
          'a new webhook: a new status message (the old webhook can\'t edit the old one)')


def test_off(folder):
    print('no webhook: nothing')
    a, d = make(folder, hook=None)
    a.update(R.alerts_view(FakeCrowd(one_on_one()), FakeRelay(2)))
    a.step(1.0)
    a.step(100.0)
    check(not d.calls, 'no webhook file: no request at all')
    with open(a.path, 'w') as f:
        f.write('https://example.com/api/webhooks/1/x\n')
    a.step(200.0)
    check(not d.calls, 'a file without a Discord webhook address: nothing either')
    check(not os.path.exists(os.path.join(folder, 'match_alerts_state.json')), 'and no state file written')
    with open(a.path, 'w') as f:
        f.write(HOOK + '\n')
    os.utime(a.path, (time.time() + 5, time.time() + 5))
    a.step(300.0)
    check(d.methods() == ['POST', 'POST'], 'the webhook added later: picked up without a restart')


def test_failures(folder):
    print('Discord failing')
    log = []
    a, d = make(folder, log=log)
    live = R.alerts_view(FakeCrowd(one_on_one()), FakeRelay(2))
    a.update(live)
    d.script = [(429, {'message': 'You are being rate limited.', 'retry_after': 7.5, 'global': False}, {})]
    a.step(100.0)
    check(a.hold_until == 107.5, '429: waits retry_after (7.5 s)')
    a.step(105.0)
    check(len(d.calls) == 1, 'nothing sent while waiting')
    a.step(108.0)
    check(d.methods() == ['POST', 'POST', 'POST'] and len(a.alerts) == 1 and a.status_id,
          'then the alert and the status message')
    d.script = [(429, None, {'Retry-After': '3'})]
    a.update(R.alerts_view(FakeCrowd(one_on_one(), four()), FakeRelay(6)))
    a.step(200.0)
    check(a.hold_until == 203.0, '429 without a JSON answer: its Retry-After header')
    url_err = R.urllib.error.URLError('timed out ' + HOOK)
    d.script = [TimeoutError(HOOK), url_err, (500, {'message': HOOK}, {})]
    a.step(300.0)
    a.step(300.0 + R.ALERTS_RETRY)
    a.step(300.0 + 2 * R.ALERTS_RETRY)
    fails_logged = [m for m in log if 'trying again' in m]
    check(len([m for m in fails_logged if 'not reached' in m]) == 1, 'a timeout, then no network: logged once')
    a.step(300.0 + 3 * R.ALERTS_RETRY)
    check(any('reached again' in m for m in log) and HOOK.split('/')[-1] not in str(a.sent),
          'then it works again (logged once)')
    d.script = [(401, {'message': '401: Unauthorized'}, {})]
    a.update(R.alerts_view(FakeCrowd(), FakeRelay(0)))
    a.step(1000.0)
    check(a.hold_until == 1000.0 + R.ALERTS_REFUSED_WAIT, 'the webhook refused (deleted?): waits %d s' % R.ALERTS_REFUSED_WAIT)

    # the thread: never in the relay's way, whatever Discord does
    b, d2 = make(tempfile.mkdtemp(dir=folder), log=log)
    d2.delay = 1.5
    b.start()
    worst = 0.0
    for k in range(20):
        t0 = time.perf_counter()
        b.update(R.alerts_view(FakeCrowd(one_on_one(st=k % 3)), FakeRelay(k)))
        worst = max(worst, time.perf_counter() - t0)
        time.sleep(0.05)
    check(worst < 0.01, 'update() never waits for Discord (worst %.2f ms while a request takes 1.5 s)' % (worst * 1000))
    check(b.thread.is_alive() and d2.calls, 'the work happens on its own thread')
    c, d3 = make(tempfile.mkdtemp(dir=folder), log=log)
    c.http = lambda *x: (_ for _ in ()).throw(RuntimeError('broken ' + HOOK))
    c.read_hook = lambda now: 1 / 0             # (a bug inside a round: the thread must not die of it)
    c.start()
    c.update(R.alerts_view(FakeCrowd(one_on_one()), FakeRelay(2)))
    time.sleep(1.5)
    check(c.thread.is_alive() and any('ZeroDivisionError' in m for m in log),
          'an error inside: logged, and the thread carries on')
    return log


def test_logs(logs):
    print('the webhook never in the log')
    text = '\n'.join(logs)
    token = HOOK.rsplit('/', 1)[-1]
    check(bool(logs), '%d log lines looked at' % len(logs))
    check(token not in text and 'webhooks/' not in text and HOOK2.rsplit('/', 1)[-1] not in text,
          'no webhook address or token in any line (errors carrying it included)')
    a = R.MatchAlerts(os.path.join(tempfile.gettempdir(), 'nope.cfg'), lambda m: None)
    a.url = HOOK
    check(token not in a.scrub('failed: ' + HOOK) and token not in a.scrub(token), 'scrub() takes it out of any text')


def test_cfg(folder):
    print('discord.local.cfg: the live-arenas= line (tools/deploy_relay.py)')
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'tools'))
    import deploy_relay as D
    p = os.path.join(folder, 'discord.local.cfg')

    def write(text):
        with open(p, 'w', encoding='utf-8') as f:
            f.write(text)
    write('server-alerts=https://discord.com/api/webhooks/1/private\nmatch-alerts=%s\nlive-arenas=%s\n' % (HOOK2, HOOK))
    check(D.match_alerts_hook([p]) == HOOK, 'live-arenas= is read (before match-alerts=, whatever the order)')
    write('match-alerts=%s\n' % HOOK2)
    check(D.match_alerts_hook([p]) == HOOK2, 'match-alerts= alone: read too')
    write('server-alerts=https://discord.com/api/webhooks/1/private\n')
    try:
        D.match_alerts_hook([p])
        check(False, 'no line: refused')
    except SystemExit as e:
        check('live-arenas=' in str(e) and 'private' not in str(e), 'no line: refused, naming live-arenas= (no address)')
    write('live-arenas=https://example.com/x/%s\n' % HOOK.rsplit('/', 1)[-1])
    try:
        D.match_alerts_hook([p])
        check(False, 'not a webhook: refused')
    except SystemExit as e:
        check(HOOK.rsplit('/', 1)[-1] not in str(e), 'not a Discord webhook: refused, the value not in the message')
    a = R.MatchAlerts(p, lambda m: None, http=FakeDiscord())
    write('live-arenas=%s\n' % HOOK)
    a.read_hook(0.0)
    check(a.url == HOOK, 'the relay\'s webhook file takes a live-arenas= line too')


def main():
    folder = tempfile.mkdtemp()
    try:
        test_view()
        test_parse()
        f1 = os.path.join(folder, 'a')
        os.mkdir(f1)
        a, d, log1 = test_flow(f1)
        test_restart(f1, a, d)
        f2 = os.path.join(folder, 'b')
        os.mkdir(f2)
        test_off(f2)
        f3 = os.path.join(folder, 'c')
        os.mkdir(f3)
        log3 = test_failures(f3)
        test_logs(log1 + log3)
        f4 = os.path.join(folder, 'd')
        os.mkdir(f4)
        test_cfg(f4)
    finally:
        shutil.rmtree(folder, ignore_errors=True)
    print('%d passed, %d failed' % (passed, fails))
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
