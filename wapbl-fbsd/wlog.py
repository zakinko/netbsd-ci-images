#!/usr/bin/env python3
# ubuntu で走る: wlog.py <nbdkit の log> <label> <sb> <inoblk> <inolen> <log> <loglen>
# 数は byte。rc が sector 77、79、81 を 3 sector 読んだ所で mount、umount、
# 終わりに区切り、その間の書き込みを順に SB (標準 superblock)、I (log の
# inode の block)、L (log、続くものは一つに)、o (その他) で出す。
import re, sys
f, lab = sys.argv[1], sys.argv[2]
sb, io, il, lo, ll = (int(x) for x in sys.argv[3:8])
marks = {77 * 512: 'mount', 79 * 512: 'umount', 81 * 512: 'end'}
ph, seq = None, []
def out():
    if ph is not None and ph != 'end':
        print('T %s %s: %s' % (lab, ph, ' '.join(seq)))
for line in open(f, errors='replace'):
    m = re.search(r' (Read|Write) id=\d+ offset=0x([0-9a-f]+) count=0x([0-9a-f]+)', line)
    if not m:
        continue
    o, c = int(m.group(2), 16), int(m.group(3), 16)
    if m.group(1) == 'Read':
        if c == 3 * 512 and o in marks:
            out(); ph, seq = marks[o], []
        continue
    if ph is None or ph == 'end':
        continue
    if o <= sb < o + c:
        t = 'SB'
    elif o < io + il and io < o + c:
        t = 'I'
    elif o < lo + ll and lo < o + c:
        t = 'L'
    else:
        t = 'o'
    if t == 'L' and seq and seq[-1] == 'L':
        continue
    seq.append(t)
out()
