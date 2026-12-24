#!/usr/bin/env python3
# Damage inodes of an UFS1 or UFS2 image, little endian.
#   poke.py snap <good> <kind> <out>	the first snapshot (NetBSD, no check hash)
#	short	its size is 100 bytes
#	sgone	that, and it has no links
#	zero	the length of its list of blocks is 0
#	big	... is 2^40
#	last	the last snapshot is 100 bytes long
#	trunc	the first was truncated to 100 bytes, its blocks are gone
#	trlast	the same of the last one
#   poke.py blocks <img> <delta> <ino>..  add to di_blocks (UFS1, no check hash)
# Offsets from ufs/ffs/fs.h and ufs/ufs/dinode.h.
import shutil, struct, sys

NDADDR, FSMAXSNAP = 12, 20
SNAPINUM = 1116				# fs_snapinum


def superblock(f):
    for sb, want in ((65536, 0x19540119), (8192, 0x011954)):
        f.seek(sb)
        s = f.read(8192)
        if struct.unpack_from('<I', s, 1372)[0] == want:
            return s, want == 0x19540119
    sys.exit('no superblock')


class Image:
    def __init__(self, f):
        self.f = f
        self.s, self.u2 = superblock(f)
        self.iblkno, self.cgoff, self.cgmask = (self.u32(o) for o in (16, 24, 28))
        self.bsize, self.fsize, self.frag = (self.u32(o) for o in (48, 52, 56))
        self.ipg, self.fpg = self.u32(184), self.u32(188)
        self.size = struct.unpack_from('<q', self.s, 1080)[0] if self.u2 else self.u32(36)

    def u32(self, o):
        return struct.unpack_from('<I', self.s, o)[0]

    def inode(self, i):
        cg, r = divmod(i, self.ipg)
        isz = 256 if self.u2 else 128
        n = self.bsize // isz
        start = cg * self.fpg
        if not self.u2:
            start += self.cgoff * (cg & ~self.cgmask & 0xffffffff)
        return (start + self.iblkno + r // n * self.frag) * self.fsize + r % n * isz

    def snaps(self):
        v = [self.u32(SNAPINUM + 4 * i) for i in range(FSMAXSNAP)]
        return v[:v.index(0)] if 0 in v else v

    def put(self, o, fmt, v):
        self.f.seek(o)
        self.f.write(struct.pack('<' + fmt, v))

    def pointer(self, o):
        n = 8 if self.u2 else 4
        self.f.seek(o)
        return int.from_bytes(self.f.read(n), 'little')

    def truncate(self, at):
        """Leave 100 bytes in one fragment, as a truncate would."""
        w, db = (8, 112) if self.u2 else (4, 40)
        keep = self.pointer(at + db) > 2	# not BLK_NOCOPY, BLK_SNAP
        for i in range(1 if keep else 0, NDADDR + 3):
            self.put(at + db + w * i, 'Q' if self.u2 else 'I', 0)
        self.put(at + (16 if self.u2 else 8), 'Q', 100)
        self.put(at + (24 if self.u2 else 104), 'Q' if self.u2 else 'I',
            self.fsize // 512 if keep else 0)

    def block(self, i, lbn):
        """The fragment where a block of a file is."""
        w = 8 if self.u2 else 4
        db, ib = (112, 208) if self.u2 else (40, 88)
        if lbn < NDADDR:
            return self.pointer(self.inode(i) + db + w * lbn)
        lbn -= NDADDR
        n = self.bsize // w
        level = 0
        while lbn >= n ** (level + 1):
            lbn -= n ** (level + 1)
            level += 1
        p = self.pointer(self.inode(i) + ib + w * level)
        for k in range(level, -1, -1):
            p = self.pointer(p * self.fsize + w * (lbn // n ** k % n))
        return p


def snap(good, kind, out):
    shutil.copyfile(good, out)
    with open(out, 'r+b') as f:
        m = Image(f)
        ino = m.snaps()[-1 if kind in ('last', 'trlast') else 0]
        at = m.inode(ino)
        if kind in ('short', 'sgone', 'last'):
            m.put(at + (16 if m.u2 else 8), 'Q', 100)
        if kind == 'sgone':
            m.put(at + 2, 'H', 0)
        if kind in ('trunc', 'trlast'):
            m.truncate(at)
        if kind in ('zero', 'big'):
            a = m.block(ino, (m.size + m.frag - 1) // m.frag) * m.fsize
            f.seek(a)
            print('list of', struct.unpack('<q', f.read(8))[0], 'at', a)
            m.put(a, 'q', 0 if kind == 'zero' else 1 << 40)
        print(kind, 'inode', ino, 'of', m.snaps())


def blocks(img, delta, inos):
    with open(img, 'r+b') as f:
        m = Image(f)
        assert not m.u2
        for i in inos or m.snaps()[:1]:
            o = m.inode(int(i)) + 104
            f.seek(o)
            m.put(o, 'I', struct.unpack('<I', f.read(4))[0] + delta)


if sys.argv[1] == 'snap':
    snap(*sys.argv[2:5])
else:
    blocks(sys.argv[2], int(sys.argv[3]), sys.argv[4:])
