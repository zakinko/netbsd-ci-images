#!/usr/bin/python3
"""finfo.py IMAGE: 32 bit、v2、fragment 1024 の image で、block の番号が昇順でない FINFO を数える"""
import struct, sys
f = open(sys.argv[1], 'rb').read(); n = bad = 0
for a in range(0, len(f) - 1023, 1024):
    if f[a + 8:a + 12] != b'\x61\x15\x06\x00': continue
    o = a + 48
    for i in range(struct.unpack_from('<H', f, a + 20)[0]):
        if o + 16 > a + 1024: break
        nb, _, ino, last = struct.unpack_from('<4I', f, o); o += 16
        if o + 4 * nb > a + 1024: break
        lbn = struct.unpack_from('<%di' % nb, f, o); o += 4 * nb; n += 1
        data = [b for b in lbn if b >= 0]
        if ino != 1 and data != sorted(data):
            bad += 1
            if bad < 6: print('T finfo at', a // 1024, 'ino', ino, 'last', last, 'blocks', *lbn)
print('T finfo', n, 'not in order', bad)
