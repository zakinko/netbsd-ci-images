# Render the snapshots of two images block by block, as the BSDs do, and compare:
#   snapview.py <before.img> <after.img>
# An empty pointer means the block in its place, 1 and 2 a block that was not in use.
# The indirect blocks of a snapshot are in its own view too, and change with every
# copy; FreeBSD does not copy those either (ffs_copyonwrite(), "everything of our own").
import struct, sys
class FS:
    def __init__(s, fn):
        s.d = open(fn, 'rb').read()
        for sb in (65536, 8192):
            m = struct.unpack_from('<I', s.d, sb + 1372)[0]
            if m in (0x19540119, 0x011954): break
        s.u2 = m == 0x19540119; S = s.d[sb:sb + 8192]
        u = lambda o: struct.unpack_from('<I', S, o)[0]
        s.sblkno, s.cblkno, s.iblkno, s.dblkno, s.cgoff, s.cgmask = (u(o) for o in (8, 12, 16, 20, 24, 28))
        s.ncg, s.bs, s.fs, s.frag, s.ipg, s.fpg = (u(o) for o in (44, 48, 52, 56, 184, 188))
        s.size = struct.unpack_from('<q', S, 1080)[0] if s.u2 else u(36)
        s.isz = 256 if s.u2 else 128; s.inopb = s.bs // s.isz
        s.snaps = []
        for x in struct.unpack_from('<20I', S, 1116):
            if not x: break
            s.snaps.append(x)
    def cgb(s, g): return g * s.fpg + (0 if s.u2 else s.cgoff * (g & ~s.cgmask))
    def iblk(s, i): return s.cgb(i // s.ipg) + s.iblkno + i % s.ipg // s.inopb * s.frag
    def nums(s, o, n): return struct.unpack_from('<%d%s' % (n, 'q' if s.u2 else 'I'), s.d, o)
    def view(s, ino):
        o = s.iblk(ino) * s.fs + ino % s.ipg % s.inopb * s.isz
        p = s.nums(o + (112 if s.u2 else 40), 15); out = list(p[:12]); s.own = set(); n = s.bs // (8 if s.u2 else 4)
        def rec(b, lv):
            s.own.add(b // s.frag)
            for q in s.nums(b * s.fs, n):
                if lv: rec(q, lv - 1) if q > 2 else None
                else: out.append(q)
        for lv in range(3):
            if p[12 + lv]: rec(p[12 + lv], lv)
        return out[:(s.size + s.frag - 1) // s.frag]
    def blk(s, l, q):
        if q in (1, 2): return bytes(s.bs)
        a = (q or l * s.frag) * s.fs
        return s.d[a:a + s.bs].ljust(s.bs, b'\0')
    def what(s, l):
        f = l * s.frag; g = f // s.fpg; r = f - s.cgb(g)
        for lim, n in ((0, 'before'), (s.sblkno, 'boot'), (s.cblkno, 'superblock'), (s.iblkno, 'cg')):
            if r < lim: return 'cg%d %s' % (g, n)
        if r < s.dblkno: return 'cg%d inodes %d..' % (g, g * s.ipg + (r - s.iblkno) // s.frag * s.inopb)
        return 'cg%d data+%d' % (g, r - s.dblkno)
A, B = FS(sys.argv[1]), FS(sys.argv[2])
print('R   snapshots', A.snaps, B.snaps); bad = 0
for i in A.snaps:
    va, vb = A.view(i), B.view(i); n = same = mine = 0; own = {}
    for l, (p, q) in enumerate(zip(va, vb)):
        if q > 2: own[q] = own.get(q, 0) + 1
        x, y = A.blk(l, p), B.blk(l, q)
        if x == y: same += p != q; continue
        if l in A.own: mine += 1; continue
        n += 1
        if n <= 8:
            k = [j for j in range(A.bs) if x[j] != y[j]]
            print(f'R     ino {i} block {l} pointer {p} -> {q}, {A.what(l)}: {len(k)} bytes differ, {k[0]}..{k[-1]}; {x[k[0]:k[0]+16].hex()} -> {y[k[0]:k[0]+16].hex()}')
    dup = sum(v > 1 for v in own.values()); bad += n + dup
    print(f'R   snapshot {i}: {len(va)} blocks, {same} copied or taken since, {n} differ, {mine} of its own indirect blocks changed, {dup} pointers twice')
sys.exit(bad != 0)
