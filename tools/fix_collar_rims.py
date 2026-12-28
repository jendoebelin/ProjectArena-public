"""Collar rims drawn from both sides (the owner's MOJO pictures, 2026-12-24: a thin line in the neck, the arena through it).

VECTOR, NIGHTFORGE, SCARAB and SENTINEL: the piece that closes the collar's edge toward the neck faces inward, and the game
draws a face from its front only, so between collar and neck one looked through. Its material is marked two-sided.

    py -3.10 tools/fix_collar_rims.py [--check]
"""
import os
import struct
import sys

from fix_neck_seams import ASSETS

RIM = {'14': 1, '15': 1, '21': 6, '22': 5}   # (suit: the section of its rim)


def main():
    check, bad = '--check' in sys.argv, 0
    for t, s in RIM.items():
        for g in 'mf':
            path = os.path.join(ASSETS, 'av_top_%s_%s.mdl' % (t, g))
            from fix_neck_seams import read
            m = read(path)
            d = bytearray(open(path, 'rb').read())
            at = len(d) - len(m['tail']) + 172 * m['secs'][s][2] + 40
            assert d[len(d) - len(m['tail']):] == m['tail']
            fl = struct.unpack_from('<I', d, at)[0]
            if fl & 1:
                continue
            bad += 1
            if not check:
                struct.pack_into('<I', d, at, fl | 1)
                open(path, 'wb').write(d)
    print('collar rims: ' + ('%d %s' % (bad, 'one-sided' if check else 'made two-sided') if bad else 'two-sided'))
    return 1 if check and bad else 0


if __name__ == '__main__':
    sys.exit(main())
