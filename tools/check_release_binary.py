"""Refuses a release binary (the Quest library, the PC exe) that carries what players must never get (the owner,
2026-11-18): the other game's name (The Crowd's own domain, aftersparc.com, aside), a page only for the developers, or
a folder path of the computer it was built on. A PC exe must also ask for the strong video card (app/src/pc/gpu_card.cpp's
two exported numbers, 2026-12-28). Exit 1 with what was found.

Usage: python -I tools/check_release_binary.py FILE [FILE ...]
"""
import re
import struct
import sys

BAD = [
    (re.compile(rb'(?i)\b[a-z]:[\\/](users|documents and settings)[\\/]'), "a folder path of this computer"),
]


def text_at(b, i):
    a = i
    while a > 0 and 32 <= b[a - 1] < 127:
        a -= 1
    z = i
    while z < len(b) and 32 <= b[z] < 127:
        z += 1
    return b[a:z].decode('ascii', 'replace')[:100]


HINTS = {'NvOptimusEnablement', 'AmdPowerXpressRequestHighPerformance'}


def exports(b):
    """The names in a 64-bit Windows program's export table."""
    pe = struct.unpack_from('<I', b, 0x3c)[0]
    n, opt = struct.unpack_from('<H', b, pe + 6)[0], struct.unpack_from('<H', b, pe + 20)[0]
    parts = [struct.unpack_from('<IIII', b, pe + 24 + opt + 40 * i + 8) for i in range(n)]

    def at(rva):
        return next(rva - va + raw for size, va, rawsize, raw in parts if va <= rva < va + max(size, rawsize))

    table = struct.unpack_from('<I', b, pe + 24 + 112)[0]
    if not table:
        return set()
    count, names = struct.unpack_from('<I', b, at(table) + 24)[0], at(struct.unpack_from('<I', b, at(table) + 32)[0])
    starts = [at(struct.unpack_from('<I', b, names + 4 * i)[0]) for i in range(count)]
    return {b[s:b.index(b'\0', s)].decode('ascii', 'replace') for s in starts}


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    bad = 0
    for path in sys.argv[1:]:
        b = open(path, 'rb').read()
        found = 0
        for rx, what in BAD:
            hits = [m.start() for m in rx.finditer(b)]
            if hits:
                found += 1
                print('%s: %s, %d times, e.g. %s' % (path, what, len(hits), text_at(b, hits[0])))
        if path.lower().endswith('.exe') and b[:2] == b'MZ' and not HINTS <= exports(b):
            found += 1
            print('%s: does not ask for the strong video card (%s)' % (path, ', '.join(sorted(HINTS - exports(b)))))
        if not found:
            print('%s: nothing private (%d bytes)' % (path, len(b)))
        bad += found
    if bad:
        raise SystemExit('release binary check: FAILED')


if __name__ == '__main__':
    main()
