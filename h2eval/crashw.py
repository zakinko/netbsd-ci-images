#!/usr/bin/env python3
# Write files whose every 4K block says who wrote it, and record what fsync
# has promised.  An acknowledgment goes to a partition of the same disk with
# O_DIRECT and no flush, so the write log says what had been promised at any
# point of it, and to a log on the host for the runs that are only killed.
#   crashw.py DIR ACKDEV HOSTLOG WORKER SECONDS [EPOCH]
import json, mmap, os, random, struct, sys, time

d, dev, hl, w, secs = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4]), int(sys.argv[5])
ep = int(sys.argv[6]) if len(sys.argv) > 6 else 0
d = '%s/w%d' % (d, w)
os.makedirs(d, exist_ok=True)
r = random.Random((ep << 8) | w)
afd = os.open(dev, os.O_WRONLY | os.O_DIRECT)
hfd = os.open(hl, os.O_WRONLY | os.O_CREAT | os.O_APPEND, 0o644)
m = mmap.mmap(-1, 4096)
slot = 0
seq = ep * 1000000

def ack(**k):
    global slot, seq
    seq += 1
    k.update(w=w, q=seq)
    b = json.dumps(k).encode()
    m[:] = (b + b'\n').ljust(4096, b' ')
    os.pwrite(afd, m, (w * 256 + slot % 256) * 4096)
    slot += 1
    os.write(hfd, b + b'\n')

def blocks(name, gen, first, n):
    out = []
    for i in range(first, first + n):
        h = b'H2CK' + struct.pack('<QQ', gen, i) + name.encode().ljust(40, b'\0')
        x = random.Random(gen * 1000003 + i).randbytes(700)
        out.append((h + x).ljust(2048, b'.') * 2)
    return b''.join(out)

def fsdir():
    f = os.open(d, os.O_RDONLY)
    os.fsync(f)
    os.close(f)

fsdir()
gen = ep * 1000000 + 1
NB = 160
for i in range(4):
    p = '%s/ow%d' % (d, i)
    if not os.path.exists(p):
        with open(p, 'wb') as f:
            f.write(blocks('w%d/ow%d' % (w, i), gen, 0, NB))
            f.flush(); os.fsync(f.fileno())
        fsdir()
        ack(op='ow', f='ow%d' % i, gen=gen, n=NB)
mine = []
n = 0
end = time.time() + secs
while time.time() < end:
    gen += 1
    k = r.randrange(10)
    if k < 4:                           # a new file
        f = 'n%d.%d' % (ep, n); n += 1
        c = r.choice([1, 1, 2, 5, 16, 17, 40])
        fd = os.open(d + '/' + f, os.O_WRONLY | os.O_CREAT, 0o644)
        os.write(fd, blocks('w%d/%s' % (w, f), gen, 0, c))
        os.fsync(fd); os.close(fd); fsdir()
        ack(op='new', f=f, gen=gen, n=c); mine.append(f)
    elif k < 7:                         # overwrite in place, whole file
        f = 'ow%d' % r.randrange(4)
        fd = os.open(d + '/' + f, os.O_RDWR)
        b = blocks('w%d/%s' % (w, f), gen, 0, NB)
        if r.random() < .5:
            os.pwrite(fd, b, 0)
        else:
            with mmap.mmap(fd, NB * 4096) as mm:
                mm[:] = b
                mm.flush()
        os.fsync(fd); os.close(fd)
        ack(op='ow', f=f, gen=gen, n=NB)
    elif k < 9:                         # replace by rename
        f = 'rn%d' % r.randrange(3)
        t = d + '/tmp%d' % w
        c = r.choice([1, 3, 20])
        fd = os.open(t, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o644)
        os.write(fd, blocks('w%d/%s' % (w, f), gen, 0, c))
        os.fsync(fd); os.close(fd)
        os.rename(t, d + '/' + f); fsdir()
        ack(op='rn', f=f, gen=gen, n=c)
    elif mine:
        f = mine.pop(r.randrange(len(mine)))
        ack(op='deling', f=f, gen=gen, n=0)
        os.unlink(d + '/' + f); fsdir()
        ack(op='del', f=f, gen=gen, n=0)
print('writer %d: %d acknowledgments' % (w, slot))
