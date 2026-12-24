#!/usr/bin/env python3
# cut.py LOG OUT N SEED: blklogwrites (dm-log-writes の形) の記録を N か所で切り、
# その時までの書き込みだけを持つ image を OUT に並べる。どこで切ったかと、その前の印を出す。
# 切る所は印と印の間を単位に、印の順番と種だけで決めるので、kernel が違っても同じ操作の同じ頃になる。
import random, struct, sys

FS, SLOT = 131072 * 512, 132096 * 512
MAGIC = 0x6a736677736872	# drivers/md/dm-log-writes.c WRITE_LOG_MAGIC


def entries(f):
    f.seek(0)
    magic, _, _, ss = struct.unpack('<QQQI', f.read(28))
    assert magic == MAGIC and ss == 512
    f.seek(ss)
    while True:
        h = f.read(ss)
        if len(h) < ss:
            return
        sec, nr, flags, dlen = struct.unpack('<QQQQ', h[:32])
        if (sec, nr, flags) == (0, 0, 0) or sec * 512 >= SLOT:
            return
        n = 0 if flags & 4 else nr * ss
        d = f.read(n) if n else f.read(0)
        if flags & 8:
            return
        yield sec, flags, d


def main():
    log, out, n, seed = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
    ev, marks = [], []
    with open(log, 'rb') as f:
        for sec, _, d in entries(f):
            if not d:
                continue
            if d[:5] == b'MARK ':
                marks.append((len(ev), d.split(b'\n')[0][5:].decode()))
            else:
                ev.append((sec * 512, d))
    names = [m[1] for m in marks]
    a, b = names.index('mounted'), names.index('end')
    # 印の間ごとに (印の番号, 何割の所か) を種から引く
    rng = random.Random(seed)
    cuts = []
    for _ in range(n):
        k, x = a + int(rng.random() * (b - a)), rng.random()
        lo, hi = marks[k][0], marks[k + 1][0]
        cuts.append((lo + int(x * (hi - lo + 1)), k, x))
    cuts.sort()
    img, pos, C = bytearray(SLOT), 0, 65536
    zero = bytes(C)
    with open(out, 'wb') as g:
        g.truncate(n * SLOT)
        for i, (c, k, x) in enumerate(cuts):
            while pos < c:
                o, d = ev[pos]
                img[o:o + len(d)] = d
                pos += 1
            for o in range(0, FS, C):
                if img[o:o + C] != zero:
                    g.seek(i * SLOT + o)
                    g.write(img[o:o + C])
            print(f'K {i} write {c}/{marks[b][0]} mark {k}+{x:.2f} op {names[k]}')
    print(f'K writes {len(ev)} marks {len(marks)}')


main()
