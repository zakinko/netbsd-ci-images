#!/usr/bin/python3
"""bad.py IMAGE KIND: 使用中の segment の summary を、badsum なら inode の番号を大きくして壊し
(checksum は合わなくなる)、badeio なら読めなくする blkdebug の設定を出す。32 bit、v2 だけ"""
import struct, sys
f = open(sys.argv[1], 'r+b')
def u32(p, n=1):
    f.seek(p); return struct.unpack('<%dI' % n, f.read(4 * n))
assert u32(8192)[0] == 0x070162
ssize, fsize, ident = u32(8192 + 12)[0], u32(8192 + 24)[0], u32(8192 + 368)[0]
nseg, s0, cur = u32(8192 + 116)[0], u32(8192 + 348)[0], u32(8192 + 168)[0]
print('# ssize', ssize, 'fsize', fsize, 'nseg', nseg, 's0addr', s0)
hits = []
for seg in range(1, nseg):
    a = s0 * fsize + seg * ssize
    s = u32(a, 13)
    if s[2] == 0x061561 and s[4] == ident and s[5] & 0xffff:
        hits.append((struct.unpack('<Q', struct.pack('<2I', *s[8:10]))[0], seg, a))
hits.sort()
hits = hits[:-3]                # 新しい物は log の端に近い
print('# segments', len(hits))
for serial, seg, a in hits:
    if sys.argv[2] == 'badsum':
        f.seek(a + 48 + 8); f.write(struct.pack('<I', 0x7ffffff0))
    else:
        print('[inject-error]\nevent = "read_aio"\nerrno = "5"\nsector = "%d"\nonce = "off"\n' % (a // 512))
