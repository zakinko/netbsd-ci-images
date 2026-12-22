# 細工 image を作る (UFS2、cgoffset の無い UFS1)
#   get <img>                 ncg ipg fpg fsize cssize
#   set <img> <field> <n>     cssize / ncg を n に
#   ino <img> <path>          path の inode 番号
#   dirino <img> <path> <n>   path の項目の inode 番号を n にし、元の inode を n の場所へ写す
#   db0 <img> <path> <n>      path の inode の di_db[0] を n に
#   size <img> <n>            UFS2 の fs_size (ncg*fpg と同じ値の所) を n に
#   db <img> <path> <i> <n>   path の inode の di_db[i] を n に
#   sb <img> <off> <n>        superblock の off の 32bit を n に
#   cgall <img> <off> <n>     全 cg の header の off の 32bit を n に
#   cgbits <img> <cg> <bit> <n>  cg の空き map の bit から n 個 (1 = 空き)
#   tail <img>                最後の cg の最後の block の fragment 番号と fs_size
#   ifill <img>               最後の cg の inode を ipg-1 番以外使用中にし、initediblk = ipg、niblk = ipg+inopb
#   mark <img> <frag>         frag を 0xaa で埋める
#   peek <img> <frag>         frag の先頭 4 byte
#   cg <img> <cg> <off> <n>   一つの cg の header の off の 32bit を n に
#   cgmagic <img> <cg>        cg の header の cg_magic (64bit で数えた場所)
#   hash <img> <frag> <n>     frag から n fragment の sha256 の頭
import struct, sys
cmd, img = sys.argv[1:3]
f = open(img, 'r+b')
for sb in (65536, 8192):
    f.seek(sb + 1372)
    magic = struct.unpack('<I', f.read(4))[0]
    if magic in (0x19540119, 0x011954):
        break
# makefs 20190105 puts the UFS2 superblock at 8192, so go by the magic
ufs2 = magic == 0x19540119
def rd(o, n):
    f.seek(o); return f.read(n)
def u32(o):
    return struct.unpack('<I', rd(sb + o, 4))[0]
iblkno, cgoff, cgmask, ncg, bsize, fsize, frag = (u32(o) for o in (16, 24, 28, 44, 48, 52, 56))
ipg, fpg, cssize = u32(184), u32(188), u32(156)
inopb = u32(120)
fssize = struct.unpack('<q', rd(sb + 1080, 8))[0] if ufs2 else u32(36)
cblkno = u32(12)
def cgloc(cg):
    start = cg * fpg + (0 if ufs2 else cgoff * (cg & ~cgmask & 0xffffffff))
    return (start + cblkno) * fsize
isz = 256 if ufs2 else 128
def iloc(ino):
    cg, r = divmod(ino, ipg)
    start = cg * fpg + (0 if ufs2 else cgoff * (cg & ~cgmask & 0xffffffff))
    blk, off = divmod(r, bsize // isz)
    return (start + iblkno + blk * frag) * fsize + off * isz
def db(ino, i):
    o = iloc(ino)
    return (o + 112 + 8 * i, '<q') if ufs2 else (o + 40 + 4 * i, '<i')
def size(ino):
    return struct.unpack('<Q', rd(iloc(ino) + (16 if ufs2 else 8), 8))[0]
def entries(ino):
    o, fmt = db(ino, 0)
    blk = struct.unpack(fmt, rd(o, struct.calcsize(fmt)))[0]
    base = blk * fsize; data = rd(base, min(size(ino), bsize)); p = 0
    while p < len(data):
        d, rl, t, nl = struct.unpack('<IHBB', data[p:p + 8])
        if rl == 0:
            break
        yield base + p, d, data[p + 8:p + 8 + nl].decode()
        p += rl
def lookup(path):
    ino, at = 2, None
    for c in path.strip('/').split('/'):
        at, ino = next((a, d) for a, d, n in entries(ino) if n == c)[:2]
    return ino, at
if cmd == 'get':
    print(ncg, ipg, fpg, fsize, cssize, iblkno)
elif cmd == 'set':
    f.seek(sb + {'cssize': 156, 'ncg': 44}[sys.argv[3]]); f.write(struct.pack('<I', int(sys.argv[4])))
elif cmd == 'ino':
    print(lookup(sys.argv[3])[0])
elif cmd == 'dirino':
    ino, at = lookup(sys.argv[3]); n = int(sys.argv[4])
    raw = rd(iloc(ino), isz)
    f.seek(iloc(n)); f.write(raw)
    f.seek(at); f.write(struct.pack('<I', n))
elif cmd == 'db0':
    o, fmt = db(lookup(sys.argv[3])[0], 0)
    f.seek(o); f.write(struct.pack(fmt, int(sys.argv[4])))
elif cmd == 'size':
    at = [o for o in range(sb + 1000, sb + 1360, 8)
          if struct.unpack('<q', rd(o, 8))[0] == ncg * fpg]
    assert ufs2 and len(at) == 1, at
    f.seek(at[0]); f.write(struct.pack('<q', int(sys.argv[3])))
elif cmd == 'db':
    o, fmt = db(lookup(sys.argv[3])[0], int(sys.argv[4]))
    f.seek(o); f.write(struct.pack(fmt, int(sys.argv[5])))
elif cmd == 'sb':
    f.seek(sb + int(sys.argv[3])); f.write(struct.pack('<I', int(sys.argv[4]) & 0xffffffff))
elif cmd == 'cgall':
    for cg in range(ncg):
        f.seek(cgloc(cg) + int(sys.argv[3])); f.write(struct.pack('<I', int(sys.argv[4]) & 0xffffffff))
elif cmd == 'cgbits':
    o = cgloc(int(sys.argv[3]))
    freeoff = struct.unpack('<I', rd(o + 96, 4))[0]
    b, n = int(sys.argv[4]), int(sys.argv[5])
    print(''.join(str(rd(o + freeoff + (i >> 3), 1)[0] >> (i & 7) & 1) for i in range(b, b + n)))
elif cmd == 'tail':
    print((ncg - 1) * fpg + fpg - frag, fssize)
elif cmd == 'ifill':
    o = cgloc(ncg - 1)
    iusedoff = struct.unpack('<I', rd(o + 92, 4))[0]
    f.seek(o + iusedoff); f.write(b'\xff' * ((ipg - 1) // 8))
    for b in range((ipg - 1) // 8 * 8, ipg - 1):
        v = rd(o + iusedoff + b // 8, 1)[0] | 1 << (b & 7)
        f.seek(o + iusedoff + b // 8); f.write(bytes([v]))
    f.seek(o + 120); f.write(struct.pack('<I', ipg))
    f.seek(o + 116); f.write(struct.pack('<I', ipg + inopb))
    print(ncg - 1)
elif cmd == 'sbvals':
    print(' '.join('%s=%d' % (n, struct.unpack('<i', rd(sb + o, 4))[0]) for n, o in
                   (('sbsize', 104), ('fmask', 76), ('npsect', 132), ('nsect', 168), ('spc', 172), ('nrpos', 1360), ('interleave', 136), ('trackskew', 140))))
elif cmd == 'mark':
    f.seek(int(sys.argv[3]) * fsize); f.write(b'\xaa' * fsize)
elif cmd == 'peek':
    print(rd(int(sys.argv[3]) * fsize, 4).hex())
elif cmd == 'cg':
    f.seek(cgloc(int(sys.argv[3])) + int(sys.argv[4])); f.write(struct.pack('<I', int(sys.argv[5]) & 0xffffffff))
elif cmd == 'cgmagic':
    print(hex(struct.unpack('<I', rd(cgloc(int(sys.argv[3])) + 4, 4))[0]))
elif cmd == 'hash':
    import hashlib
    print(hashlib.sha256(rd(int(sys.argv[3]) * fsize, int(sys.argv[4]) * fsize)).hexdigest()[:16])
f.close()
