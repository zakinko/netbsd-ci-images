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
def put(b, o, fmt, v):
    struct.pack_into(fmt, b, o, v)
def inode(b, a):                # 最初の inode block の最初の inode の番号 (di_inumber、dinode.h)
    n = struct.unpack_from('<H', b, 22)[0]
    if n:
        d = struct.unpack_from('<I', b, fsize - 4)[0] * fsize
        for i in range(8):
            f.seek(d + i * 128 + INUM)
            if u32(d + i * 128 + INUM)[0]:
                f.seek(d + i * 128 + INUM); f.write(struct.pack('<I', BIG)); break
INUM = 4; BIG = 0xfffffff0 if sys.argv[2] == 'badinodebig' else 1000000
FIX = {'badino': lambda b, a: put(b, 56, '<I', 1000000), 'badinode': inode, 'badinodebig': inode,
    'badiaddr': lambda b, a: put(b, fsize - 4, '<I', 0x7ffffff0),
    'badino0': lambda b, a: put(b, 56, '<I', 0),
    'badnfinfo': lambda b, a: put(b, 20, '<H', 50), 'badnblocks': lambda b, a: put(b, 48, '<I', 5000),
    'badninos': lambda b, a: put(b, 22, '<H', 60000), 'badlast': lambda b, a: put(b, 60, '<I', 0x7ffffc00)}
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
    if sys.argv[2] in FIX:      # checksum は合わせる
        f.seek(a); b = bytearray(f.read(fsize)); FIX[sys.argv[2]](b, a); x = 0
        for i in range(4, fsize, 2):
            x ^= b[i] | b[i + 1] << 8
        b[0:4] = struct.pack('<I', x); f.seek(a); f.write(b)
    elif sys.argv[2] == 'badsum':
        f.seek(a + 48 + 8); f.write(struct.pack('<I', 0x7ffffff0))
    else:
        print('[inject-error]\nevent = "read_aio"\nerrno = "5"\nsector = "%d"\nonce = "off"\n' % (a // 512))
