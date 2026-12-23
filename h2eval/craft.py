#!/usr/bin/env python3
# Change one field of a HAMMER2 volume and make every check code above it
# right again, as somebody who means harm would.
#   craft.py IMAGE CASE        one of the named cases
#   craft.py IMAGE fuzz SEED   a few random fields
# Offsets are those of sys/vfs/hammer2/hammer2_disk.h.
import hashlib, random, struct, sys

M = (1 << 64) - 1
P1, P2, P3, P4, P5 = (11400714785074694791, 14029467366897019727, 1609587929392839161,
                      9650029242287828579, 2870177450012600261)
rot = lambda x, r: ((x << r) | (x >> (64 - r))) & M

def xxh64(b, seed):
    n, i = len(b), 0
    rnd = lambda a, x: rot((a + x * P2) & M, 31) * P1 & M
    if n >= 32:
        v = [(seed + P1 + P2) & M, (seed + P2) & M, seed, (seed - P1) & M]
        for l in struct.iter_unpack('<4Q', b[:n & ~31]):
            v = [rnd(a, x) for a, x in zip(v, l)]
        i = n & ~31
        h = (rot(v[0], 1) + rot(v[1], 7) + rot(v[2], 12) + rot(v[3], 18)) & M
        for a in v:
            h = ((h ^ rnd(0, a)) * P1 + P4) & M
    else:
        h = (seed + P5) & M
    h = (h + n) & M
    while i + 8 <= n:
        h = (rot(h ^ rnd(0, struct.unpack_from('<Q', b, i)[0]), 27) * P1 + P4) & M; i += 8
    if i + 4 <= n:
        h = (rot(h ^ struct.unpack_from('<I', b, i)[0] * P1 & M, 23) * P2 + P3) & M; i += 4
    while i < n:
        h = rot(h ^ b[i] * P5 & M, 11) * P1 & M; i += 1
    h = (h ^ h >> 33) * P2 & M; h = (h ^ h >> 29) * P3 & M
    return h ^ h >> 32

T = []
for i in range(256):
    c = i
    for _ in range(8):
        c = c >> 1 ^ (0x82F63B78 if c & 1 else 0)
    T.append(c)
def crc(b):
    c = 0xffffffff
    for x in b:
        c = T[(c ^ x) & 255] ^ c >> 8
    return c ^ 0xffffffff

class Ref:
    """A blockref: its place in the block that holds it, and that block's own."""
    def __init__(s, off, up, pos):
        s.off, s.up, s.pos = off, up, pos   # byte offset on the disk, parent Ref, offset inside it
    def load(s):
        b = rd(s.off, 128)
        s.type, s.meth, _, s.kb = b[0], b[1], b[2], b[3]
        s.key, = struct.unpack_from('<Q', b, 8)
        s.do, = struct.unpack_from('<Q', b, 0x20)
        s.bytes = 1 << (s.do & 63) if s.do & 63 else 0
        s.data = s.do & ~63
        return s

f = open(sys.argv[1], 'r+b')
def rd(o, n):
    f.seek(o); return f.read(n)
def wr(o, b):
    f.seek(o); f.write(b)

zone, best = None, -1
for z in range(4):
    h = rd(z << 31, 65536)
    if len(h) == 65536 and h[:8] == struct.pack('<Q', 0x48414d3205172011) and \
       struct.unpack_from('<I', h, 65532)[0] == crc(h[:65532]):
        t, = struct.unpack_from('<Q', h, 0x78)
        if t > best:
            zone, best = z << 31, t
assert zone is not None

def fix(ref):
    """The block below ref changed: put its check code right, and so on up."""
    while ref is not None:
        r = Ref(ref.off, ref.up, 0).load()
        m = r.meth >> 4
        b = rd(r.data, r.bytes) if 0 < r.bytes <= 65536 else b''
        if r.type == 4 and r.bytes == 0:
            pass                            # the check area is the name
        elif m == 3:
            wr(r.off + 0x40, struct.pack('<Q', xxh64(b, 0x4d617474446c6c6e)))
        elif m == 2 or m == 5:
            wr(r.off + 0x40, struct.pack('<I', crc(b)))
        elif m == 4:
            d = struct.unpack('<4Q', hashlib.sha256(b).digest())
            wr(r.off + 0x40, struct.pack('<3Q', d[0], d[1], d[2] ^ d[3]))
        ref = ref.up
    h = bytearray(rd(zone, 65536))
    struct.pack_into('<I', h, 0x1e0 + 24, crc(h[512:1024]))
    struct.pack_into('<I', h, 0x1e0 + 28, crc(h[:508]))
    struct.pack_into('<I', h, 65532, crc(h[:65532]))
    wr(zone, h)

def walk(base, n, up, depth=0):
    for i in range(n):
        r = Ref(base + i * 128, up, i * 128).load()
        if r.type == 0 or depth > 12:
            continue
        r.depth = depth
        yield r
        if r.type == 1 and r.bytes == 1024:
            if not rd(r.data + 0x51, 1)[0] & 1:     # DIRECTDATA
                yield from walk(r.data + 512, 4, r, depth + 1)
        elif r.type in (2, 5):
            yield from walk(r.data, r.bytes // 128, r, depth + 1)

refs = list(walk(zone + 0x200, 4, None))
fm = list(walk(zone + 0x800, 4, None))
ino = [r for r in refs if r.type == 1]
otype = lambda r: rd(r.data + 0x50, 1)[0]
pfs = [r for r in ino if rd(r.data + 0x51, 1)[0] & 2 and rd(r.data + 0x87, 1)[0] != 8]
inpfs = [r for r in ino if r not in pfs and r.depth > 1]
files = [r for r in inpfs if otype(r) == 2]
dirent = [r for r in refs if r.type == 4]
dat = [r for r in refs if r.type == 3]
ind = [r for r in refs if r.type == 2]
print('zone %#x: %d inodes, %d pfs, %d dirents, %d data, %d indirect, %d freemap' % (
    zone, len(ino), len(pfs), len(dirent), len(dat), len(ind), len(fm)))

def bref(r, off, fmt, v):
    wr(r.off + off, struct.pack(fmt, v)); fix(r); print('bref type %d at %#x +%#x = %#x' % (r.type, r.off, off, v))
def inode(r, off, fmt, v):
    wr(r.data + off, struct.pack(fmt, v)); fix(r); print('inode at %#x +%#x = %#x' % (r.data, off, v))
inum = lambda r: struct.unpack('<Q', rd(r.data + 0x58, 8))[0]
c = sys.argv[2]
short = [r for r in dirent if r.bytes == 0]
long = [r for r in dirent if r.bytes]
if c == 'none':
    fix(refs[-1])
elif c == 'namlen-nodata':              # a name said to be in a block that is not there
    bref(short[0], 0x38, '<H', 100)
elif c == 'namlen-long':                # a name longer than its block
    r = max(long, key=lambda r: r.data & 0xffff)
    print('block ends %#x before the 64K' % (65536 - (r.data & 0xffff) - r.bytes)); bref(r, 0x38, '<H', 4000)
elif c == 'inode-short':                # an inode in a 64 byte block, the last of its 64K
    r = max(files, key=lambda r: r.data & 0xffff)
    wr((r.data & ~0xffff) + 65472, rd(r.data, 64)); bref(r, 0x20, '<Q', (r.data & ~0xffff) + 65472 | 6)
elif c == 'pfs-namelen':
    inode(pfs[-1], 0x80, '<H', 60000)
elif c == 'dataoff-range':
    bref(dat[0], 0x20, '<Q', 1 << 50 | 16)
elif c == 'dataoff-header':             # data that is the volume header
    bref(dat[0], 0x20, '<Q', 1 << 31 | 16)
elif c == 'radix-63':
    bref(dat[0], 0x20, '<Q', dat[0].data | 63)
elif c == 'radix-33':
    bref(dat[0], 0x20, '<Q', dat[0].data | 33)
elif c == 'keybits':
    bref(dat[0], 3, 'B', 200)
elif c == 'keybits-ind':
    bref(ind[0], 3, 'B', 64)
elif c == 'loop':                       # an indirect block that holds itself, unchecked
    r = ind[0]
    b = bytearray(rd(r.off, 128)); b[1] &= 15
    wr(r.off, b); wr(r.data, bytes(b) * 1 + bytes(r.bytes - 128)); fix(r)
    print('indirect at %#x holds itself' % r.data)
elif c == 'size-neg':
    inode(files[0], 0x60, '<Q', M - 5)
elif c == 'size-huge':
    inode(files[0], 0x60, '<Q', (1 << 63) - 1)
elif c == 'symlink-size':
    inode([r for r in inpfs if otype(r) == 7][0], 0x60, '<Q', 1 << 40)
elif c == 'direct-size':
    r = [r for r in files if rd(r.data + 0x51, 1)[0] & 1][0]; inode(r, 0x60, '<Q', 500000)
elif c == 'type-ino':
    inode(files[0], 0x50, 'B', 200)
elif c == 'type-bref':
    bref(dat[0], 0, 'B', 99)
elif c == 'comp':
    bref(dat[0], 1, 'B', dat[0].meth & 0xf0 | 9)
elif c == 'check':
    bref(dat[0], 1, 'B', dat[0].meth & 15 | 0xd0)
elif c == 'inum-dup':                   # two files say they are one inode
    inode(files[1], 0x58, '<Q', inum(files[0]))
elif c == 'dir-self':                   # an entry that names its own directory's inode
    bref(short[0], 0x30, '<Q', 1)
elif c == 'freemap-linear':
    r = [r for r in fm if r.type == 6][0]
    for i in range(r.bytes // 128):
        wr(r.data + i * 128, struct.pack('<i', -4096))
    fix(r); print('linear of every bitmap is -4096')
elif c == 'freemap-free':               # everything said to be free
    r = [r for r in fm if r.type == 6][0]
    for i in range(3, r.bytes // 128):
        wr(r.data + i * 128 + 0x1c, struct.pack('<I', 4 << 20)); wr(r.data + i * 128 + 0x40, bytes(64))
    fix(r); print('every bitmap empty')
elif c == 'fuzz':
    r = random.Random(int(sys.argv[3]))
    for _ in range(r.choice([1, 1, 2, 3])):
        x = r.choice(r.choice([refs, refs, ino, dirent, ind or refs, fm]))
        v = r.choice([0, 1, 2, 5, 6, 10, 16, 17, 63, 64, 127, 128, 200, 255, r.randrange(256)])
        if x.type == 1 and x.bytes == 1024 and r.random() < .6:
            o = r.choice([0, 1, 4, 0x50, 0x51, 0x54, 0x55, 0x58, 0x59, 0x60, 0x61, 0x63, 0x67, 0x68, 0x78,
                          0x80, 0x81, 0x82, 0x83, 0x85, 0x86, 0x87, 0x88, 0x8f, r.randrange(1024)])
            wr(x.data + o, bytes([v])); fix(x); print('inode %#x +%#x = %d' % (x.data, o, v))
        elif x.type in (2, 5, 6) and r.random() < .3:
            o = r.randrange(x.bytes); wr(x.data + o, bytes([v])); fix(x)
            print('block type %d %#x +%#x = %d' % (x.type, x.data, o, v))
        else:
            o = r.choice([0, 1, 3, 4, 5, 8, 9, 15, 0x20, 0x20, 0x21, 0x22, 0x23, 0x24, 0x27, 0x30, 0x38, 0x39, 0x3a])
            wr(x.off + o, bytes([v])); fix(x); print('bref type %d %#x +%#x = %d' % (x.type, x.off, o, v))
else:
    sys.exit('no such case')
