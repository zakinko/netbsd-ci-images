#!/usr/bin/env python3
# Fill a tree with known contents: gen.py base DIR | mutate DIR | aged DIR
import os, random, sys

root = sys.argv[2]
W = (b'the quick brown fox jumps over the lazy dog ' b'HAMMER2 blockref indirect freemap ' * 40)

def data(kind, n, seed):
    r = random.Random(seed)
    if kind == 'rand':
        return r.randbytes(n)
    if kind == 'text':
        o = r.randrange(len(W))
        s = (W[o:] + W * (n // len(W) + 2))[:n]
        return s
    if kind == 'zero':
        return bytes(n)
    out = []
    left = n
    while left > 0:
        k = min(left, r.choice([4096, 16384, 65536, 65536, 131072, 1000]))
        out.append(data(r.choice(['rand', 'text', 'zero']), k, r.random()))
        left -= k
    return b''.join(out)

def put(p, b):
    with open(os.path.join(root, p), 'wb') as f:
        f.write(b)

SIZES = [0, 1, 511, 512, 513, 1023, 1024, 1025, 4095, 4096, 4097, 16383, 16384,
         16385, 32768, 65535, 65536, 65537, 131071, 131072, 200000, 1048576, 4194305]

def base():
    for d in sorted(os.listdir(root)):
        if not d.startswith(('c_', 'k_')):
            continue
        for k in ('rand', 'text', 'zero', 'mix'):
            for s in SIZES:
                put('%s/%s.%d' % (d, k, s), data(k, s, '%s%s%d' % (d, k, s)))
    os.mkdir(root + '/big')
    with open(root + '/big/mix.700m', 'wb') as f:
        for i in range(700):
            f.write(data('mix' if i % 2 else 'rand', 1 << 20, i))
    # The indirect levels are reached by logical offset, not by data.
    with open(root + '/big/holes.3g', 'wb') as f:
        r = random.Random(7)
        for i in range(200):
            f.seek(r.randrange(3 << 30))
            f.write(data('rand', r.randrange(1, 100000), i))
        f.truncate(3 << 30)
    with open(root + '/big/holes.unaligned', 'wb') as f:
        for i in range(50):
            f.seek(i * 300007)
            f.write(b'x' * (i + 1))
        f.truncate(50 * 300007 + 12345)
    p = root + '/deep'
    os.mkdir(p)
    for i in range(120):
        p += '/d%03d' % i
        os.mkdir(p)
        if i % 10 == 0:
            with open(p + '/f', 'wb') as f:
                f.write(data('text', i * 100, i))
    os.mkdir(root + '/wide')
    for i in range(20000):
        with open(root + '/wide/entry-%05d' % i, 'wb') as f:
            f.write(b'%d\n' % i)
    os.mkdir(root + '/names')
    for i in (1, 60, 63, 64, 65, 128, 200, 254, 255):
        for c in 'ab':
            put('names/' + c * i, c.encode() * i)
    put('names/' + '日本語のとても長い名前' * 7, b'utf8')
    with open(os.fsencode(root) + b'/names/\xff\xfe\x01 raw', 'wb') as f:
        f.write(b'raw bytes')
    # Same directory hash prefix is common among near names.
    for i in range(300):
        put('names/coll.%c%c' % (97 + i % 26, 97 + i // 26), b'c%d' % i)
    os.mkdir(root + '/links')
    put('links/h0', data('mix', 300000, 'h'))
    for i in range(1, 40):
        os.link(root + '/links/h0', root + '/links/h%d' % i)
    os.link(root + '/links/h0', root + '/names/far-link')
    for i, t in enumerate(['h0', '../big/mix.700m', '/no/such', 'x' * 255, ('y' * 99 + '/') * 10]):
        os.symlink(t, root + '/links/s%d' % i)
    os.mkfifo(root + '/links/fifo')
    os.mkdir(root + '/attr')
    for m in (0, 0o400, 0o4755, 0o2711, 0o1777, 0o777):
        put('attr/m%o' % m, b'm')
        os.chown(root + '/attr/m%o' % m, 1000 + m, 2000 + m)
        os.chmod(root + '/attr/m%o' % m, m)
    for i, t in enumerate([0, 1, 2 ** 31 - 1, 2 ** 31, 2 ** 32 + 5, 1234567890]):
        put('attr/t%d' % i, b't')
        os.utime(root + '/attr/t%d' % i, (t, t + 0.123456))

def mutate():
    r = random.Random(99)
    with open(root + '/big/mix.700m', 'r+b') as f:
        for i in range(300):
            f.seek(r.randrange(700 << 20))
            f.write(data('mix', r.randrange(1, 200000), 'm%d' % i))
        f.truncate((650 << 20) + 777)
    for i in range(0, 20000, 3):
        os.unlink(root + '/wide/entry-%05d' % i)
    for i in range(1, 20000, 3):
        os.rename(root + '/wide/entry-%05d' % i, root + '/wide/moved-%05d' % i)
    for d in sorted(os.listdir(root)):
        if d.startswith(('c_', 'k_')):
            for s in SIZES[::2]:
                with open(root + '/%s/mix.%d' % (d, s), 'ab') as f:
                    f.write(data('mix', 70000, 'a%s%d' % (d, s)))
            for s in SIZES[1::2]:
                os.truncate(root + '/%s/rand.%d' % (d, s), s // 2)
            os.unlink(root + '/%s/text.1048576' % d)
    os.unlink(root + '/links/h7')
    os.rename(root + '/links/h8', root + '/deep/h8')
    with open(root + '/links/h9', 'r+b') as f:
        f.write(b'changed after the snapshot')

def aged():
    r = random.Random(5)
    live = []
    n = 0
    for p in range(6):
        for i in range(400):
            q = root + '/a%05d' % n
            n += 1
            with open(q, 'wb') as f:
                f.write(data(r.choice(['rand', 'mix']), r.randrange(1, 1200000), n))
            live.append(q)
        r.shuffle(live)
        for q in live[:200]:
            os.unlink(q)
        del live[:200]
        os.sync()

{'base': base, 'mutate': mutate, 'aged': aged}[sys.argv[1]]()
