#!/usr/bin/env python3
# badsnap.py <good.img> <out.img> <s1|s2> <size|-> <list length|-> <links|->: 一つの snapshot の inode と一覧の長さを書き換える。
# size が trunc なら、よその OS の truncate の形 (100 byte、block は無し)。長さの n は fs の block 数、n1 は n + 1。
import sys
src = open('fs-probe/send/ufs-bsdkeep/bsdfix/poke.py').read().split('if sys.argv[1]')[0]
exec(src)
good, out, which, size, length, links = sys.argv[1:7]
shutil.copyfile(good, out)
with open(out, 'r+b') as f:
    m = Image(f)
    ino = m.snaps()[0 if which == 's1' else -1]
    at = m.inode(ino)
    nblk = (m.size + m.frag - 1) // m.frag
    if length != '-':
        a = m.block(ino, nblk) * m.fsize
        f.seek(a)
        old = struct.unpack('<q', f.read(8))[0]
        new = {'n': nblk, 'n1': nblk + 1}.get(length)
        new = int(length) if new is None else new
        m.put(a, 'q', new)
        print('list', old, '->', new, 'of', nblk)
    if size == 'trunc':
        m.truncate(at)
    elif size != '-':
        m.put(at + (16 if m.u2 else 8), 'Q', int(size))
    if links != '-':
        m.put(at + 2, 'H', int(links))
    print(which, 'inode', ino, 'of', m.snaps())
