#!/usr/bin/env python3
# Cut a qemu blklogwrites log at points a power failure could, and write the
# volume partition as each would leave it: everything before the last flush,
# and a random part of what came after it, down to single 4K pieces.
#   replay.py BASEDISK LOG OUTDIR COUNT SEED P1START P1SECTORS P2START
import json, os, random, struct, subprocess, sys

base, log, out = sys.argv[1:4]
count, seed, p1, p1n, p2 = map(int, sys.argv[4:9])
r = random.Random(seed)
f = open(log, 'rb')
magic, ver, nent, ss = struct.unpack('<QQQI', f.read(28))
assert magic == 0x6a736677736872, hex(magic)
ents = []
pos = ss
size = os.path.getsize(log)
for i in range(nent):
    f.seek(pos)
    h = f.read(32)
    if len(h) < 32:
        break
    sec, n, fl, dl = struct.unpack('<QQQQ', h)
    pos += ss
    ents.append((sec * ss // 512, n * ss, fl, pos))
    if not fl & 4:
        pos += n * ss
    if pos > size:
        ents.pop(); break
FLUSH, FUA, DISC = 1, 2, 4
nfl = sum(1 for e in ents if e[2] & FLUSH)
hdr = [i for i, e in enumerate(ents) if e[1] and not e[2] & DISC and
       p1 <= e[0] < p1 + p1n and (e[0] - p1) % (4 << 20) < 128 and
       (e[0] - p1) // (4 << 20) < 4]
print('log: %d entries, %d flushes, %d volume header writes' % (len(ents), nfl, len(hdr)))
# How much of the log lies between a header write and the flush before it.
nofl = 0
for i in hdr:
    j = i - 1
    while j >= 0 and not ents[j][2] & FLUSH:
        e = ents[j]
        if e[1] and p1 <= e[0] < p1 + p1n and j not in hdr:
            nofl += 1; break
        j -= 1
print('volume header writes with an unflushed write to the volume before them: %d' % nofl)
pts = set()
lo = len(ents) // 50 + 1
while len(pts) < count and len(pts) < len(ents) - lo:
    k = r.random()
    if k < .4 and hdr:
        pts.add(min(len(ents), max(lo, r.choice(hdr) + r.choice([0, 1, 1, 2, 3]))))
    else:
        pts.add(r.randrange(lo, len(ents) + 1))
# Some of them while a volume header is half written.
torn = set(i + 1 for i in r.sample(hdr, min(6, len(hdr))) if i + 1 >= lo)
pts |= torn
stable = out + '/stable.img'
with open(stable, 'wb') as s:
    s.truncate(p1n * 512)
subprocess.check_call(['dd', 'if=' + base, 'of=' + stable, 'bs=1M', 'skip=%d' % (p1 // 2048),
                       'count=%d' % (p1n // 2048), 'conv=notrunc,sparse', 'status=none'])
sf = open(stable, 'r+b')

def data(e):
    f.seek(e[3])
    return f.read(e[1])
acks = {}
done = 0
def apply(fh, e, keep):
    if not (p1 <= e[0] < p1 + p1n):
        return
    b = data(e)
    o = (e[0] - p1) * 512
    if keep == 1:
        fh.seek(o); fh.write(b)
    else:
        for q in range(0, len(b), 4096):
            if r.random() < keep:
                fh.seek(o + q); fh.write(b[q:q + 4096])
for n, c in enumerate(sorted(pts)):
    fl = c - 1
    while fl >= done and not ents[fl][2] & FLUSH:
        fl -= 1
    for i in range(done, max(done, fl)):
        if ents[i][1] and not ents[i][2] & DISC:
            apply(sf, ents[i], 1)
    done = max(done, fl)
    sf.flush()
    for i in range(0 if n == 0 else prev, c):
        e = ents[i]
        if e[1] and not e[2] & DISC and e[0] >= p2:
            try:
                a = json.loads(data(e)); acks[(a['w'], a['q'])] = a
            except ValueError:
                pass
    prev = c
    img = '%s/r%03d.img' % (out, n)
    subprocess.check_call(['cp', '--sparse=always', stable, img])
    tail = [e for e in ents[done:c] if e[1] and not e[2] & DISC and p1 <= e[0] < p1 + p1n]
    # A FUA write that has completed is on the medium.
    keep = .5 if c in torn else r.choice([0, .3, .5, .7, .95, 1])
    with open(img, 'r+b') as g:
        for e in tail:
            apply(g, e, 1 if e[2] & FUA else (keep if c in torn or r.random() < .5 else r.choice([0, 1])))
    with open('%s/r%03d.acks' % (out, n), 'w') as g:
        for a in acks.values():
            g.write(json.dumps(a) + '\n')
    if n == 0:                          # the control: old blocks, all promises
        subprocess.check_call(['cp', '--sparse=always', img, out + '/x000.img'])
    print('r%03d: cut at %d of %d, %d writes after the last flush, %d acknowledgments%s' %
          (n, c, len(ents), len(tail), len(acks), ', in a header' if c in torn else ''))
with open(out + '/x000.acks', 'w') as g:
    for a in acks.values():
        g.write(json.dumps(a) + '\n')
os.unlink(stable)
