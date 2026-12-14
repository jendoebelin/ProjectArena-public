"""Self-test for the relay's player statistics (KEY, TANK, MATCH, STATSREQ / STATS): fake games through a local relay.
Usage: python test_relay_stats.py"""
import asyncio
import os
import struct
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import projectarena_relay as R  # noqa: E402
import socket  # noqa: E402

PORT = 47798
fails = passed = 0


def check(cond, msg):
    global fails
    global passed
    print(('  ok   ' if cond else '  FAIL ') + msg)
    fails += 0 if cond else 1
    passed += 1 if cond else 0


class Fake:   # (as in test_relay.py, which runs its own test when imported)
    def __init__(self, name, version=8, app=b''):
        self.s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.s.bind(('127.0.0.1', 0))
        self.s.settimeout(0.5)
        self.name, self.version, self.app = name, version, app   # (app: the game's version after the name, 0.3.11 on)
        self.token, self.vip = bytes(16), 0

    def raw(self, ptype, body=b''):
        self.s.sendto(struct.pack('<IB', R.MAGIC, ptype) + self.token + body, ('127.0.0.1', PORT))

    def recv(self):
        try:
            return self.s.recvfrom(4096)[0]
        except socket.timeout:
            return None

    def hello(self):
        self.raw(R.HELLO, bytes([self.version]) + self.name.encode().ljust(16, bytes(1)) +
                 (bytes([len(self.app)]) + self.app if self.app else b''))
        d = self.recv()
        if d and struct.unpack_from('<IB', d)[1] == R.WELCOME:
            self.token, self.vip = d[5:21], struct.unpack_from('<I', d, 21)[0]
        return d


def stats_reply(f):
    while True:
        d = f.recv()
        if d is None:
            return None
        if struct.unpack_from('<IB', d)[1] == R.STATS:
            body = d[5:]
            hv = struct.unpack_from('<I', body)[0]
            out = []
            for k in range(2):
                known, name, *rest = struct.unpack_from('<B16s8IH', body, 4 + 51 * k)
                out.append(dict(known=known, name=name.split(b'\0')[0].decode(), matches=rest[0], wins=rest[1],
                                throws=rest[2], on_target=rest[3], hits=rest[4], blocks=rest[5], faced=rest[6],
                                catches=rest[7], top=rest[8]))
            if len(body) >= 4 + 2 * 51 + 8:   # (0.3.9 relays: each player's points from returns at the end)
                for k in range(2):
                    out[k]['returns'] = struct.unpack_from('<I', body, 4 + 2 * 51 + 4 * k)[0]
            return hv, out


async def run():
    loop = asyncio.get_running_loop()
    db = os.path.join(tempfile.mkdtemp(), 'stats.db')
    logs = []
    relay = R.Relay(8, log=logs.append, stats=R.Stats(db, log=lambda m: None))
    tr, _ = await loop.create_datagram_endpoint(lambda: relay, local_addr=('127.0.0.1', PORT))

    def blocking():
        import time
        host, guest, watcher, twin = Fake('MOJO', 8), Fake('FRIEND', 8), Fake('WATCHER', 8), Fake('TWIN', 8)
        for f in (host, guest, watcher, twin):
            f.hello()
        host.raw(R.KEY, b'H' * 16)
        guest.raw(R.KEY, b'G' * 16)
        host.raw(R.TANK, struct.pack('<II', host.vip, guest.vip))
        time.sleep(0.1)
        row0 = struct.pack('<7H', 20, 12, 7, 5, 9, 3, 2350)    # host: 20 throws, 12 on target, 7 hits, 5 of 9 blocked
        row1 = struct.pack('<7H', 18, 9, 4, 4, 11, 1, 2010)
        score = bytes([7, 4, 0, 0])
        confirm = lambda w, sc: guest.raw(R.CONFIRM, struct.pack('<IB', host.vip, w) + sc)

        def ask():
            time.sleep(0.6)   # (an asker may ask twice a second)
            watcher.raw(R.STATSREQ, struct.pack('<I', host.vip))
            return stats_reply(watcher)

        def rearm():
            for c in relay.by_addr.values():
                c.last_match = -1e9

        host.raw(R.MATCH, bytes([0]) + row0 + row1 + score)
        r = ask()
        check(r is not None and r[1][0]['matches'] == 0, 'the host\'s result alone counts for nobody (it waits for the other player)')
        confirm(0, score)
        r = ask()
        check(r is not None and r[0] == host.vip, 'a spectator asks for a host\'s players and gets an answer')
        if r:
            a, b = r[1]
            check(a['known'] and a['name'] == 'MOJO' and a['matches'] == 1 and a['wins'] == 1 and a['throws'] == 20 and
                  a['on_target'] == 12 and a['hits'] == 7 and a['blocks'] == 5 and a['faced'] == 9 and a['top'] == 2350,
                  'confirmed by the other player: the winner\'s career after one match')
            check(b['name'] == 'FRIEND' and b['matches'] == 1 and b['wins'] == 0 and b['top'] == 2010, 'the loser\'s career')
        host.raw(R.MATCH, bytes([1]) + row0 + row1 + score)   # straight after: refused (one result per 30 s per host)
        confirm(1, score)
        r = ask()
        check(r and r[1][0]['matches'] == 1, 'a second result straight after the first is not counted')
        rearm()
        host.raw(R.MATCH, bytes([0]) + row0 + row1 + score)   # the host says it won 7-4 ...
        confirm(1, bytes([4, 7, 0, 0]))                       # ... the other player saw the opposite
        r = ask()
        check(r and r[1][0]['matches'] == 1 and r[1][1]['matches'] == 1, 'when the two players disagree, the match counts for nobody')
        rearm()
        confirm(0, score)                                     # the confirmation may arrive first
        host.raw(R.MATCH, bytes([0]) + row0 + row1 + score)
        r = ask()
        check(r and r[1][0]['matches'] == 2, 'a confirmation that arrives before the host\'s result still counts')
        rearm()
        host.raw(R.MATCH, bytes([0]) + row0 + row1 + score)
        host.raw(R.CONFIRM, struct.pack('<IB', host.vip, 0) + score)   # the host can't confirm its own result
        r = ask()
        check(r and r[1][0]['matches'] == 2, 'the host can\'t confirm its own result')
        relay.pending.clear()   # (that real result would still count if the other player confirmed it in time)
        rearm()
        bad = struct.pack('<7H', 20, 12, 15, 5, 9, 3, 2350)   # more hits than balls on target
        host.raw(R.MATCH, bytes([0]) + bad + row1 + score)
        confirm(0, score)
        r = ask()
        check(r and r[1][0]['matches'] == 2, 'an impossible result counts for nobody')
        rearm()
        host.raw(R.TANK, struct.pack('<II', host.vip, 0))   # against the bot: nobody to credit
        time.sleep(0.1)
        host.raw(R.MATCH, bytes([0]) + row0 + row1 + score)
        r = ask()
        check(r and r[1][0]['matches'] == 2 and r[1][1]['known'] == 0, 'a match against the bot is not counted')
        # privacy: the table holds only salted hashes of the keys; the salt and the table are private files
        raw = open(db, 'rb').read()
        check((b'H' * 16).hex().encode() not in raw and b'HHHHHHHHHHHHHHHH' not in raw, 'the table never stores a player\'s key')
        if os.name == 'posix':
            check(os.stat(db).st_mode & 0o077 == 0 and os.stat(db + '.salt').st_mode & 0o077 == 0,
                  'the table and its salt are readable by the server\'s account only')
        s2 = R.Stats(db, log=lambda m: None)
        check(s2.get(s2.ident(b'H' * 16))[1] == 2, 'the table survives a relay restart (the same salt)')
        # the same player from two places is logged
        logs.clear()
        twin.raw(R.KEY, b'G' * 16)
        time.sleep(0.2)
        check(any('connected twice' in m for m in logs), 'the same player connected from two places is logged')
        # DELETE: a player removes their own statistics
        guest.raw(R.DELETE)
        time.sleep(0.2)
        host.raw(R.TANK, struct.pack('<II', host.vip, guest.vip))
        r = ask()
        check(r and r[1][1]['matches'] == 0 and r[1][0]['matches'] == 2, 'DELETE removes that player\'s statistics, nobody else\'s')
        # the privacy policy's 24 months: a player unseen that long is removed, a current one stays
        s3 = R.Stats(db, log=lambda m: None)
        s3.db.execute('INSERT INTO players (key, name, matches, first_seen, last_seen) VALUES (?, ?, 5, 0, ?)',
                      ('old', 'GONE', int(time.time()) - 25 * 30 * 86400))
        s3.db.commit()
        s3.purge()
        check(s3.get('old') is None and s3.get(s3.ident(b'H' * 16)) is not None, 'statistics unseen for 24 months are removed')
        # 0.3.8: a HOTDOG match (no shields) counts in the career and in the hotdog mode; standard matches in theirs
        rearm()
        before = s3.get(s3.ident(b'H' * 16))[1]
        host.raw(R.MATCH, bytes([0]) + row0 + row1 + score + bytes([1]))
        confirm(0, score)
        time.sleep(0.3)
        s4 = R.Stats(db, log=lambda m: None)
        md = s4.modes(s4.ident(b'H' * 16))
        check(s4.get(s4.ident(b'H' * 16))[1] == before + 1 and md.get(1, (0, 0))[:2] == (1, 1),
              'a hotdog match counts in the career and in the hotdog mode (1 match, 1 win)')
        check(md.get(R.MODE_LESSER, (0,))[0] == 2 and 0 not in md,
              'results without a mode byte (0.3.7 hosts, which have no options) count as LESSER, the standard as it was')
        guest.raw(R.DELETE)
        time.sleep(0.3)
        s5 = R.Stats(db, log=lambda m: None)
        check(s5.modes(s5.ident(b'G' * 16)) == {}, 'DELETE removes the player\'s modes too')
        # 0.3.9 (GitHub #14, astrobleem): throws on target are literal; points from returns come separately
        relay.pending.clear(), relay.confirms.clear()   # (the earlier tests' unused confirmations)
        host.raw(R.TANK, struct.pack('<II', host.vip, guest.vip))
        rearm()
        base = ask()
        thrower = struct.pack('<7H', 1, 1, 0, 0, 1, 0, 1200)    # one throw, on target (blocked)
        defender = struct.pack('<7H', 0, 0, 1, 1, 1, 0, 0)      # never threw: blocked it back and scored with it
        sc = bytes([0, 1, 0, 0])
        host.raw(R.MATCH, bytes([1]) + thrower + defender + sc + bytes([0]) + struct.pack('<2H', 0, 1))
        confirm(1, sc)
        r = ask()
        check(base and r and all(r[1][i]['matches'] == base[1][i]['matches'] + 1 for i in range(2)),
              'a point scored with a returned ball counts for both players (no throw needed)')
        check(r and r[1][1].get('returns') == 1 and r[1][1]['hits'] == base[1][1]['hits'] + 1 and r[1][0].get('returns') == 0,
              'STATS ends with each player\'s points from returns')
        for bad, rh, why in ((struct.pack('<7H', 0, 1, 1, 1, 1, 0, 0), 1, 'a return counted as a throw on target'),
                             (struct.pack('<7H', 0, 0, 1, 0, 1, 0, 0), 1, 'points from returns without a block'),
                             (struct.pack('<7H', 0, 0, 2, 1, 1, 0, 0), 1, 'a hit from a throw that was never on target'),
                             (struct.pack('<7H', 0, 0, 0, 1, 1, 0, 0), 1, 'more points from returns than hits')):
            rearm()
            host.raw(R.MATCH, bytes([1]) + thrower + bad + sc + bytes([0]) + struct.pack('<2H', 0, rh))
            confirm(1, sc)
            r2 = ask()
            check(r and r2 and r2[1][1]['matches'] == r[1][1]['matches'], 'refused: ' + why)
        # an older host (0.3.8) counted returns as throws on target: more on target than thrown is capped, not refused
        rearm()
        before = ask()
        legacy = struct.pack('<7H', 0, 1, 1, 1, 1, 0, 0)   # the issue's defender as 0.3.8 counted them
        host.raw(R.MATCH, bytes([1]) + thrower + legacy + sc + bytes([0]))
        confirm(1, sc)
        r3 = ask()
        check(before and r3 and r3[1][1]['matches'] == before[1][1]['matches'] + 1 and
              r3[1][1]['on_target'] == before[1][1]['on_target'] and r3[1][1]['throws'] == before[1][1]['throws'],
              'an older host\'s returned-ball match counts, its throws on target capped at its throws')
        # THE EFFORT CARD (0.3.30; the owner, 2026-12-12): the mode at byte 38 (0 STANDARD .. 4 HARDER); byte 33 the
        # mode as older relays know it. An older host's standard (byte 33 = 0) is LESSER's, as the standard so far
        def modes_now():
            time.sleep(0.3)
            s = R.Stats(db, log=lambda m: None)
            return s.modes(s.ident(b'H' * 16))

        rets = struct.pack('<2H', 0, 0)
        # (the host's game version, as its HELLO says it: STANDARD from 0.3.31 is another; the code review, 2026-12-13)
        for app, want in ((b'0.3.31', '0.3.31'), (b'0.3.30-pico2', '0.3.30'), (b'0.3.26.1', '0.3.26.1')):
            v = Fake('VERSIONS', 8, app)
            v.hello()
            vc = relay.by_vip.get(v.vip)
            check(vc is not None and vc.app == want and
                  (R.version_tuple(vc.app) >= R.STANDARD_FROM) == (want == '0.3.31'),
                  'HELLO\'s version %s: the relay keeps %s (the STANDARD from 0.3.31 %s)' %
                  (app.decode(), want, 'is it' if want == '0.3.31' else 'is not'))
            v.s.close()
        hc = relay.by_vip[host.vip]
        hc.app = '0.3.30'
        for tail, want, why in ((bytes([2]) + rets + bytes([0]), 2, 'a 0.3.30 host\'s STANDARD match (LIVELY WALLS alone) is '
                                 'custom from 0.3.31'),
                                (bytes([2]) + rets + bytes([0]), 0, '0.3.31 a 0.3.31 host\'s STANDARD match is STANDARD\'s '
                                 '(byte 33 says custom, for older relays)'),
                                (bytes([2]) + rets + bytes([0]), 0, '0.3.31.1 a later host\'s STANDARD match is STANDARD\'s'),
                                (bytes([0]) + rets + bytes([3]), 3, 'a 0.3.30 host\'s LESSER match is LESSER\'s'),
                                (bytes([2]) + rets + bytes([4]), 4, 'a 0.3.30 host\'s HARDER match is HARDER\'s'),
                                (bytes([1]) + rets + bytes([1]), 1, 'a 0.3.30 host\'s HOTDOG match is HOTDOG\'s'),
                                (bytes([0]) + rets, 3, 'an older host\'s standard match (0.3.9 to 0.3.29) is LESSER\'s'),
                                (bytes([0]), 3, 'a 0.3.8 host\'s standard match is LESSER\'s'),
                                (bytes([2]) + rets, 2, 'an older host\'s custom match stays custom'),
                                (bytes([1]) + rets, 1, 'an older host\'s HOTDOG match stays HOTDOG\'s'),
                                (bytes([0]) + rets + bytes([9]), 3, 'a mode byte this relay doesn\'t know: byte 33 says')):
            hc.app = why.split(' ')[0] if why[0].isdigit() else '0.3.30'   # (a why that starts with a version: that host's)
            before = modes_now()
            rearm()
            relay.pending.clear(), relay.confirms.clear()   # (the refused results' confirmations above, never used)
            logs.clear()
            host.raw(R.MATCH, bytes([0]) + row0 + row1 + score + tail)
            confirm(0, score)
            after = modes_now()
            grew = [m for m in after if after[m][0] != before.get(m, (0,))[0]]
            check(grew == [want] and after[want][0] == before.get(want, (0,))[0] + 1 and
                  any('confirmed, %s)' % R.MODE_NAMES[want] in m for m in logs), why)
        # an older table (before 0.3.9) gets the new column; its players keep their numbers
        import sqlite3
        old = os.path.join(tempfile.mkdtemp(), 'old.db')
        o = sqlite3.connect(old)
        o.execute('CREATE TABLE players (key TEXT PRIMARY KEY, name TEXT, ' + ', '.join('%s INTEGER DEFAULT 0' % f for f in R.STAT_FIELDS) +
                  ', top_speed INTEGER DEFAULT 0, first_seen INTEGER, last_seen INTEGER)')
        o.execute('INSERT INTO players (key, name, matches, hits, first_seen, last_seen) VALUES (?, ?, 3, 5, ?, ?)',
                  ('k', 'OLD', int(time.time()), int(time.time())))
        o.commit()
        o.close()
        s6 = R.Stats(old, log=lambda m: None)
        g = s6.get('k')
        check(g is not None and g[1] == 3 and g[5] == 5 and g[10] == 0, 'an older table is upgraded: same numbers, 0 points from returns')
        s6.add('k', 'OLD', True, (2, 1, 2, 1, 1, 0), 900, 0, 1)
        check(s6.get('k')[10] == 1 and s6.modes('k')[0][0] == 1, 'the upgraded table counts points from returns')
        # THE EFFORT CARD's move (0.3.30; the owner: "the stats so far move to LESSER's table"): a table from before it
        # has its standard rows made LESSER's at the first start, added into a LESSER row already there; once
        mig = os.path.join(tempfile.mkdtemp(), 'mig.db')
        o = sqlite3.connect(mig)
        cols = ', '.join('%s INTEGER DEFAULT 0' % f for f in R.STAT_FIELDS)
        o.execute('CREATE TABLE players (key TEXT PRIMARY KEY, name TEXT, ' + cols + ', top_speed INTEGER DEFAULT 0, '
                  'first_seen INTEGER, last_seen INTEGER, return_hits INTEGER DEFAULT 0)')
        o.execute('CREATE TABLE player_modes (key TEXT, mode INTEGER, ' + cols + ', top_speed INTEGER DEFAULT 0, '
                  'return_hits INTEGER DEFAULT 0, PRIMARY KEY (key, mode))')
        t = int(time.time())
        for key in ('a', 'b'):
            o.execute('INSERT INTO players (key, name, matches, first_seen, last_seen) VALUES (?, ?, 9, ?, ?)', (key, key.upper(), t, t))
        rows_before = {('a', 0): ((5, 3, 50, 30, 12, 8, 20, 2), 2000, 2), ('a', 1): ((2, 1, 10, 6, 3, 1, 4, 0), 1500, 0),
                       ('b', 0): ((4, 2, 40, 25, 10, 6, 15, 1), 1800, 1), ('b', 3): ((1, 1, 9, 5, 2, 2, 3, 0), 2100, 3)}
        for (key, md), (counts, top, rh) in rows_before.items():
            o.execute('INSERT INTO player_modes (key, mode, ' + ', '.join(R.STAT_FIELDS) + ', top_speed, return_hits) '
                      'VALUES (?, ?, ' + ', '.join('?' * 10) + ')', (key, md) + counts + (top, rh))
        o.commit()
        o.close()
        mlog = []
        s7 = R.Stats(mig, log=mlog.append)
        ma, mb = s7.modes('a'), s7.modes('b')
        rets_of = lambda s, key, md: s.db.execute('SELECT return_hits FROM player_modes WHERE key = ? AND mode = ?', (key, md)).fetchone()[0]
        check(0 not in ma and ma.get(3) == (5, 3, 50, 30, 12, 8, 20, 2, 2000) and rets_of(s7, 'a', 3) == 2,
              'a standard row so far is the player\'s LESSER row now (every count, the top speed, the points from returns)')
        check(ma.get(1) == (2, 1, 10, 6, 3, 1, 4, 0, 1500), 'HOTDOG\'s row is left as it was')
        check(0 not in mb and mb.get(3) == (5, 3, 49, 30, 12, 8, 18, 1, 2100) and rets_of(s7, 'b', 3) == 4,
              'added into a LESSER row already there: the counts summed, the higher top speed')
        check(s7.get('a')[1] == 9 and s7.get('b')[1] == 9, 'the careers\' totals are not touched')
        check(any('THE EFFORT CARD: 2 players' in m and '1 added' in m for m in mlog), 'the log says what was moved')
        s7.add('a', 'A', True, (3, 2, 1, 0, 1, 0), 1000, 0)   # a STANDARD match from a 0.3.30 host
        s7.db.close()
        mlog.clear()
        s8 = R.Stats(mig, log=mlog.append)
        ma = s8.modes('a')
        check(ma.get(0, (0,))[0] == 1 and ma.get(3) == (5, 3, 50, 30, 12, 8, 20, 2, 2000) and
              not any('EFFORT CARD' in m for m in mlog), 'once only: STANDARD\'s new rows stay STANDARD\'s at the next start')
        s8.db.close()
        mlog.clear()
        fresh = os.path.join(tempfile.mkdtemp(), 'fresh.db')
        s9 = R.Stats(fresh, log=mlog.append)
        check(s9.db.execute("SELECT COUNT(*) FROM meta WHERE name = 'effort_card_modes'").fetchone()[0] == 1 and
              any('THE EFFORT CARD: 0 players' in m for m in mlog), 'a new, empty table: nothing to move, and marked done')
        s9.db.close()
        # STANDARD from 0.3.31 (the owner, 2026-12-13: "make STANDARD my new save 2"): a table with 0.3.30's STANDARD
        # rows (THE EFFORT CARD's move already done) has them made custom at the first start, added into a custom row
        # already there; once
        mig2 = os.path.join(tempfile.mkdtemp(), 'mig2.db')
        o = sqlite3.connect(mig2)
        o.execute('CREATE TABLE players (key TEXT PRIMARY KEY, name TEXT, ' + cols + ', top_speed INTEGER DEFAULT 0, '
                  'first_seen INTEGER, last_seen INTEGER, return_hits INTEGER DEFAULT 0)')
        o.execute('CREATE TABLE player_modes (key TEXT, mode INTEGER, ' + cols + ', top_speed INTEGER DEFAULT 0, '
                  'return_hits INTEGER DEFAULT 0, PRIMARY KEY (key, mode))')
        o.execute('CREATE TABLE meta (name TEXT PRIMARY KEY, done INTEGER)')
        o.execute("INSERT INTO meta (name, done) VALUES ('effort_card_modes', ?)", (t,))
        for key in ('a', 'b'):
            o.execute('INSERT INTO players (key, name, matches, first_seen, last_seen) VALUES (?, ?, 9, ?, ?)', (key, key.upper(), t, t))
        rows_before = {('a', 0): ((5, 3, 50, 30, 12, 8, 20, 2), 2000, 2), ('a', 3): ((2, 1, 10, 6, 3, 1, 4, 0), 1500, 0),
                       ('b', 0): ((4, 2, 40, 25, 10, 6, 15, 1), 1800, 1), ('b', 2): ((1, 1, 9, 5, 2, 2, 3, 0), 2100, 3)}
        for (key, md), (counts, top, rh) in rows_before.items():
            o.execute('INSERT INTO player_modes (key, mode, ' + ', '.join(R.STAT_FIELDS) + ', top_speed, return_hits) '
                      'VALUES (?, ?, ' + ', '.join('?' * 10) + ')', (key, md) + counts + (top, rh))
        o.commit()
        o.close()
        mlog.clear()
        s10 = R.Stats(mig2, log=mlog.append)
        ma, mb = s10.modes('a'), s10.modes('b')
        check(0 not in ma and ma.get(2) == (5, 3, 50, 30, 12, 8, 20, 2, 2000) and rets_of(s10, 'a', 2) == 2,
              '0.3.30\'s STANDARD row is the player\'s custom row now (every count, the top speed, the points from returns)')
        check(ma.get(3) == (2, 1, 10, 6, 3, 1, 4, 0, 1500), 'LESSER\'s row is left as it was')
        check(0 not in mb and mb.get(2) == (5, 3, 49, 30, 12, 8, 18, 1, 2100) and rets_of(s10, 'b', 2) == 4,
              'added into a custom row already there: the counts summed, the higher top speed')
        check(s10.get('a')[1] == 9, 'the careers\' totals are not touched')
        check(any('STANDARD from 0.3.31: 2 players' in m and '1 added' in m for m in mlog), 'the log says what was moved')
        s10.add('a', 'A', True, (3, 2, 1, 0, 1, 0), 1000, 0)   # a STANDARD match from a 0.3.31 host
        s10.db.close()
        mlog.clear()
        s11 = R.Stats(mig2, log=mlog.append)
        check(s11.modes('a').get(0, (0,))[0] == 1 and not any('0.3.31' in m for m in mlog),
              'once only: the new STANDARD\'s rows stay STANDARD\'s at the next start')
        s11.db.close()

    await loop.run_in_executor(None, blocking)
    tr.close()


if __name__ == '__main__':
    asyncio.run(run())
    print('%d passed, %d failed' % (passed, fails))
    sys.exit(1 if fails else 0)
