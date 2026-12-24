#!/usr/bin/env python3
# window.py IMAGE LOG KIND: 記録した書き込みを一つずつ足し、その時点で落ちたら log がどう
# 見えるかを、変わった時だけ出す。KIND は trunk (控えを
# 見ない)、v5 (二つ)、v6 (fs_old_time も)。offset は fs.h と wapbl_replay.h の offsetof。
import struct, sys
MAGIC = 0x6a736677736872
img = bytearray(open(sys.argv[1], 'rb').read())
SB = 65536
KIND = sys.argv[3]
u32 = lambda o: struct.unpack_from('<I', img, o)[0]
i64 = lambda o: struct.unpack_from('<q', img, o)[0]
addr, _, blk = struct.unpack_from('<QQQ', img, SB + 872)
log = addr * blk


def head():
    # wapbl_wc_header: type 0, len 4, checksum 8, generation 12, ... head 48, tail 56
    h = [log, log + blk]
    g = [u32(o + 12) for o in h]
    o = h[1] if g[1] > g[0] else h[0]
    return o


def state():
    o = head()
    same = u32(SB + 1292) == img[SB + 209] and i64(SB + 1296) == i64(SB + 1072)
    if KIND == 'v6':
        same = same and u32(SB + 1288) == u32(SB + 32)
    if KIND == 'trunk':
        same = True
    return (bool(u32(SB + 1312) & 0x100), same, u32(o + 12), bytes(img[o + 48:o + 64]) != bytes(16), u32(o + 80), i64(o + 24))


old = (state()[2], state()[5])	# generation と wc_time
last = None
bad = n = 0
with open(sys.argv[2], 'rb') as f:
    assert struct.unpack('<Q', f.read(8))[0] == MAGIC
    f.seek(512)
    while True:
        s = state()
        # 他の OS が書いた後の fs で、落ちる前の log が replay される形
        danger = s[0] and s[1] and (s[2], s[5]) == old
        bad += danger
        if s[:5] != last:
            print(f'write {n}: wapbl {s[0]} copy-same {s[1]} log generation {s[2]} records {s[3]} flags {s[4]:#x}{" <- the old log would be replayed" if danger else ""}')
            last = s[:5]
        h = f.read(512)
        if len(h) < 512:
            break
        sec, nr, fl, _ = struct.unpack('<QQQQ', h[:32])
        if (sec, nr, fl) == (0, 0, 0) or fl & 8:
            break
        if not fl & 4:
            d = f.read(nr * 512)
            if d:
                img[sec * 512:sec * 512 + len(d)] = d
                n += 1
print(f'writes {n}, states where the old log would be replayed: {bad}')
