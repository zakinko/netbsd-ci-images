# Look into UFS1/UFS2 images (not mounted).
#   hash <img>          the FreeBSD check hashes: superblock, cylinder groups, inodes
#   ino <img> <path>..  dinode fields
#   raw <img> <ino>..   the same by number, "free" ones too
#   sb <img>            fs_clean, fs_flags, fs_metackhash, fs_quota_magic, snapshots
#   flip <img> sb|cg:N|ino:PATH   change something without the check hash
#   set <img> sb <off> <n>        a 32bit word of the superblock
#   blocks <img> <delta> <ino>..  add to di_blocks of UFS2 inodes, the check hash right
import struct, sys
T = []
for i in range(256):
    c = i
    for _ in range(8):
        c = (c >> 1) ^ (0x82f63b78 if c & 1 else 0)
    T.append(c)
def crc(b):
    c = 0xffffffff
    for x in b:
        c = T[(c ^ x) & 255] ^ (c >> 8)
    return c
cmd, img = sys.argv[1:3]
a = sys.argv[3:]
f = open(img, 'r+b' if cmd in ('flip', 'set', 'blocks') else 'rb')
def rd(o, n):
    f.seek(o); return f.read(n)
for sb, E in ((s, e) for s in (65536, 8192) for e in '<>'):
    magic = struct.unpack(E + 'I', rd(sb + 1372, 4))[0]
    if magic in (0x19540119, 0x011954):
        break
else:
    sys.exit('no superblock')
u2 = magic == 0x19540119
be = ' BE' if E == '>' else ''
S = rd(sb, 8192)
def u32(o): return struct.unpack_from(E + 'I', S, o)[0]
def s64(o): return struct.unpack_from(E + 'q', S, o)[0]
iblkno, dblkno, cgoff, cgmask, ncg, bsize, fsize, frag = (u32(o) for o in (16, 20, 24, 28, 44, 48, 52, 56))
sbsize, cgsize, ipg, fpg, cblkno = u32(104), u32(160), u32(184), u32(188), u32(12)
CK, MET, FLAGS = 1304, 1308, 1312	# fs.h of FreeBSD: right before fs_contigsumsize
assert struct.unpack_from(E + 'I', S, 1316)[0] <= 64
SNAP, QUOTA = 1116, 864 + 5 * 8
flags, met = u32(FLAGS), u32(MET)
isz = 256 if u2 else 128
def start(cg): return cg * fpg + (0 if u2 else cgoff * (cg & ~cgmask & 0xffffffff))
def cgloc(cg): return (start(cg) + cblkno) * fsize
def iloc(i):
    cg, r = divmod(i, ipg)
    return (start(cg) + iblkno + r // (bsize // isz) * frag) * fsize + r % (bsize // isz) * isz
def ptr(p, i):
    return struct.unpack_from(E + 'q', p, 112 + 8 * i)[0] if u2 else struct.unpack_from(E + 'i', p, 40 + 4 * i)[0]
def entries(ino):
    p = rd(iloc(ino), isz)
    size = struct.unpack_from(E + 'Q', p, 16 if u2 else 8)[0]
    for i in range(min(12, (size + bsize - 1) // bsize)):
        d = rd(ptr(p, i) * fsize, min(bsize, size - i * bsize)); q = 0
        while q < len(d):
            n, rl, t, nl = struct.unpack_from(E + 'IHBB', d, q)
            if not rl: break
            if n: yield n, d[q + 8:q + 8 + nl].decode()
            q += rl
def lookup(path):
    ino = 2
    for c in path.strip('/').split('/'):
        if not c: continue
        ino = next(n for n, m in entries(ino) if m == c)
    return ino
def zero(b, o): return b[:o] + b'\0\0\0\0' + b[o + 4:]
def ick(p): return struct.unpack_from(E + 'I', p, 244)[0] == crc(zero(p, 244))
def show(ino, name):
    p = rd(iloc(ino), isz)
    if u2:
        mode, nl, uid, gid, blks = struct.unpack_from(E + 'HHIII', p)
        size, blocks, at, mt, ct, bt = struct.unpack_from(E + 'QQqqqq', p, 16)
        mn, an, cn, bn, gen, kf, fl, ext, e0, e1 = struct.unpack_from(E + 'IIIIIIIIqq', p, 64)
        rev, fre, ck, s0, s1 = struct.unpack_from(E + 'QIIII', p, 232)
        o = f'blksize={blks} kernflags={kf} extsize={ext} extb={e0},{e1} freelink={fre} ckhash={"none" if not ck else "ok" if ick(p) else "BAD"} spare={s0},{s1}'
    else:
        mode, nl, old = struct.unpack_from(E + 'HHI', p)
        size, at, an, mt, mn, ct, cn = struct.unpack_from(E + 'QiIiIiI', p, 8)
        fl, blocks, gen, uid, gid, rev = struct.unpack_from(E + 'IIIIIQ', p, 100)
        o = f'off4=0x{old:08x}'
    print(f'{name} ino={ino} mode={mode:o} nlink={nl} uid={uid} gid={gid} size={size} blocks={blocks} a={at}.{an:09d} m={mt}.{mn:09d} c={ct}.{cn:09d} flags=0x{fl:x} gen={gen} modrev={rev} db0={ptr(p, 0)} {o}')
if cmd == 'sb':
    q = struct.unpack_from(E + 'I', S, QUOTA)[0]
    sn = [u32(SNAP + 4 * i) for i in range(20)]
    print(f'magic=0x{magic:x}{be} bsize={bsize} fsize={fsize} ncg={ncg} clean={S[209]} flags=0x{flags:x} metackhash=0x{met:x} ckhash=0x{u32(CK):x} quota_magic=0x{q:x} snap={[x for x in sn if x]}')
elif cmd == 'hash':
    if not flags & 0x200 or not met:
        print(f'no check hashes: flags 0x{flags:x} metackhash 0x{met:x}'); sys.exit()
    r = f'metackhash 0x{met:x}: superblock ' + ('ok' if crc(zero(S[:sbsize], CK)) == u32(CK) else 'BAD')
    ok = bad = 0
    for g in range(ncg):
        c = rd(cgloc(g), cgsize)
        if struct.unpack_from(E + 'I', c, 132)[0] == crc(zero(c, 132)): ok += 1
        else: bad += 1
    r += f', cg {ok} ok {bad} BAD'
    if u2:
        ok = bad = 0; which = []
        for i in range(2, ncg * ipg):
            p = rd(iloc(i), isz)
            if p[0:2] == b'\0\0': continue
            if ick(p): ok += 1
            else: bad += 1; which.append(i)
        r += f', inodes {ok} ok {bad} BAD {which[:6]}'
    print(r)
elif cmd == 'ino':
    for p in a:
        try: show(lookup(p), p)
        except StopIteration: print(p, 'not there')
elif cmd == 'raw':
    for i in a: show(int(i), '-')
elif cmd == 'flip':
    w = a[0]
    o = sb + 680 if w == 'sb' else cgloc(int(w[3:])) + cgsize - 8 if w.startswith('cg:') else iloc(lookup(w[4:])) + 252
    b = rd(o, 1); f.seek(o); f.write(bytes([b[0] ^ 0x55])); print('flipped', w, 'at', o)
elif cmd == 'set':
    f.seek(sb + int(a[1])); f.write(struct.pack(E + 'I', int(a[2], 0)))
elif cmd == 'blocks':
    for i in map(int, a[1:]):
        p = bytearray(rd(iloc(i), isz)); struct.pack_into(E + 'Q', p, 24, struct.unpack_from(E + 'Q', p, 24)[0] + int(a[0]))
        if struct.unpack_from(E + 'I', p, 244)[0]: struct.pack_into(E + 'I', p, 244, crc(zero(bytes(p), 244)))
        f.seek(iloc(i)); f.write(p); show(i, '-')
