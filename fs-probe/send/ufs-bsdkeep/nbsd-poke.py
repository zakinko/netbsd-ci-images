# From an UFS1 image with snapshots make short.img, file.img and gone.img:
# the first snapshot is 100 bytes long, a regular file, or has no links.
import shutil, struct, sys
SB, SNAP = 8192, 1116			# fs_snapinum, fs.h of NetBSD
def u32(b, o): return struct.unpack_from('<I', b, o)[0]
good = sys.argv[1]
with open(good, 'rb') as f: f.seek(SB); S = f.read(8192)
assert u32(S, 1372) == 0x011954
iblkno, cgoff, cgmask, bsize, fsize, frag = (u32(S, o) for o in (16, 24, 28, 48, 52, 56))
ipg, fpg, ino = u32(S, 184), u32(S, 188), u32(S, SNAP)
def iloc(i):
    cg, r = divmod(i, ipg); n = bsize // 128
    return (cg * fpg + cgoff * (cg & ~cgmask & 0xffffffff) + iblkno + r // n * frag) * fsize + r % n * 128
def poke(name, *w):
    shutil.copyfile(good, name + '.img')
    with open(name + '.img', 'r+b') as f:
        for o, fmt, v in w: f.seek(o); f.write(struct.pack('<' + fmt, v))
print('snapshot inode', ino)
poke('short', (iloc(ino) + 8, 'Q', 100))
poke('file', (SB + SNAP, 'I', 6))
poke('gone', (iloc(ino) + 2, 'H', 0))
