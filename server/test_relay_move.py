"""Self-test for MOVE MY STATS (MOVECODE / MOVEKEY, 0.3.32) and the lesson boards' names (a player's KEY or a rename
puts their name on their lesson rows): fake games through a local relay.
Usage: python test_relay_move.py"""
import asyncio
import os
import sqlite3
import struct
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import projectarena_relay as R  # noqa: E402
from test_relay_stats import Fake, check  # noqa: E402
import test_relay_stats as T  # noqa: E402

PORT = T.PORT


def reply(f, ptype):
    while True:
        d = f.recv()
        if d is None:
            return None
        if struct.unpack_from('<IB', d)[1] == ptype:
            return d[5:]


async def run():
    loop = asyncio.get_running_loop()
    db = os.path.join(tempfile.mkdtemp(), 'stats.db')
    logs = []
    stats = R.Stats(db, log=lambda m: None)
    relay = R.Relay(8, log=logs.append, stats=stats)
    tr, _ = await loop.create_datagram_endpoint(lambda: relay, local_addr=('127.0.0.1', PORT))

    def blocking():
        look = sqlite3.connect(db)
        # the lesson boards: a lesson passed as MOJO, then the same key back as ROGUE: every lesson row says ROGUE
        a = Fake('MOJO', 9)
        a.hello()
        a.raw(R.KEY, b'k' * 16)
        time.sleep(0.05)
        a.raw(R.TRAIN, struct.pack('<BBIBB', 1, 1, 14000, 5, 5))
        time.sleep(0.1)
        a.s.close()
        b = Fake('ROGUE', 9)
        b.hello()
        b.raw(R.KEY, b'k' * 16)
        time.sleep(0.1)
        names = {r[0] for r in look.execute('SELECT name FROM training')}
        check(names == {'ROGUE'}, 'a KEY puts the name played under now on the lesson rows (%s)' % names)
        b.name = 'ROGUE2'
        b.hello()   # (a rename while online: HELLO again)
        time.sleep(0.1)
        names = {r[0] for r in look.execute('SELECT name FROM training')}
        check(names == {'ROGUE2'}, 'a rename online too (%s)' % names)

        # MOVE MY STATS
        nokey = Fake('NOKEY', 9)
        nokey.hello()
        nokey.raw(R.MOVECODE)
        r = reply(nokey, R.MOVECODE)
        check(r is not None and r[:6] == bytes(6), 'no KEY sent: no code')
        b.raw(R.MOVECODE)
        r = reply(b, R.MOVECODE)
        code = r[:6].decode() if r else ''
        check(len(code) == 6 and all(ch in R.MOVE_ALPHABET for ch in code) and struct.unpack_from('<H', r, 6)[0] == R.MOVE_SECONDS,
              'a code of six from the alphabet, good for %d s (%s)' % (R.MOVE_SECONDS, code))
        b.raw(R.MOVECODE)
        r2 = reply(b, R.MOVECODE)
        check(r2 is not None and r2[:6] == bytes(6), 'asked again within 5 s: refused, the first code kept')
        other = Fake('MOJO', 9)
        other.hello()
        other.raw(R.MOVEKEY, b'ZZZZZZ' if code != 'ZZZZZZ' else b'YYYYYY')
        r = reply(other, R.MOVEKEY)
        check(r is not None and r[0] == 1, 'a wrong code: 1')
        other.raw(R.MOVEKEY, code.lower().encode())
        r = reply(other, R.MOVEKEY)
        check(r is not None and r[0] == 0 and r[1:17] == b'k' * 16, 'the right code (any case): the key')
        other.raw(R.MOVEKEY, code.encode())
        r = reply(other, R.MOVEKEY)
        check(r is not None and r[0] == 1, 'used once only')
        for _ in range(R.MOVE_TRIES):
            other.raw(R.MOVEKEY, b'QQQQQQ')
            reply(other, R.MOVEKEY)
        other.raw(R.MOVEKEY, b'QQQQQQ')
        r = reply(other, R.MOVEKEY)
        check(r is not None and r[0] == 2, 'too many wrong tries from one address: 2')
        check(not any(code in m for m in logs) and not any('kkkk' in m for m in logs), 'neither code nor key in the log')
        old = dict(relay.move_codes)
        relay.move_codes['ABCDEF'] = (b'x' * 16, time.monotonic() - R.MOVE_SECONDS - 1)
        relay.move_tries.clear()
        other.raw(R.MOVEKEY, b'ABCDEF')
        r = reply(other, R.MOVEKEY)
        check(r is not None and r[0] == 1 and 'ABCDEF' not in relay.move_codes and old == {}, 'a code that ran out: gone')
        for f in (b, nokey, other):
            f.s.close()

    await loop.run_in_executor(None, blocking)
    tr.close()


if __name__ == '__main__':
    asyncio.run(run())
    print('\n%d passed, %d failed' % (T.passed, T.fails))
    sys.exit(1 if T.fails else 0)
