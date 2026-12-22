#!/usr/bin/env python3
# Do the same random operations on the tree under test and on a reference
# tree, comparing results and data on the way.
#   ops.py TESTDIR REFDIR SEED COUNT
import ctypes, errno, mmap, os, random, sys

T, R, seed, count = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
r = random.Random(seed)
libc = ctypes.CDLL(None, use_errno=True)
libc.fallocate.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_int64, ctypes.c_int64]
os.mkdir(T); os.mkdir(R)
dirs, files, ser = [''], [], 0
bad = 0
MAX = 6 << 20

def both(name, f):
    global bad
    res = []
    for b in (T, R):
        try:
            res.append(f(b))
        except OSError as e:
            res.append('E%s' % errno.errorcode.get(e.errno, e.errno))
        except Exception as e:
            res.append('X%r' % e)
    if res[0] != res[1]:
        bad += 1
        if bad <= 20:
            print('MISMATCH seed %d: %s: %s | %s' % (seed, name, str(res[0])[:80], str(res[1])[:80]), flush=True)
    return res[1]

def new():
    global ser
    ser += 1
    d = r.choice(dirs)
    return d + '/' + r.choice('nmk') * r.choice([1, 5, 70]) + str(ser)

def buf(n):
    k = r.randrange(4)
    if k == 0:
        return r.randbytes(n)
    if k == 1:
        return bytes(n)
    if k == 2:
        return (b'compressible %d ' % r.randrange(99) * (n // 10 + 1))[:n]
    m = n // 2
    return r.randbytes(m) + bytes(n - m)

def wr(p, o, b, fl=0, sync=False):
    def f(base):
        fd = os.open(base + p, os.O_RDWR | os.O_CREAT | fl, 0o644)
        try:
            q, n = 0, 0
            while q < len(b):
                n = os.write(fd, b[q:]) if fl & os.O_APPEND else os.pwrite(fd, b[q:], o + q)
                q += n
            if sync:
                os.fsync(fd)
        finally:
            os.close(fd)
        return q
    return f

def ln():
    return r.choice([1, 100, 512, 1024, 4096, 5000, 16384, 65536, 70000, 200000, 1 << 20])

for i in range(count):
    k = r.randrange(100)
    if k < 14 or not files:
        p = new(); b = buf(ln())
        both('create ' + p, wr(p, 0, b, sync=r.random() < .1)); files.append(p)
    elif k < 34:
        p = r.choice(files); o = r.randrange(MAX); b = buf(ln())
        both('write %s %d+%d' % (p, o, len(b)), wr(p, o, b, sync=r.random() < .1))
    elif k < 42:
        p = r.choice(files); b = buf(ln())
        both('append ' + p, wr(p, 0, b, os.O_APPEND))
    elif k < 52:
        p = r.choice(files)
        n = r.choice([0, r.randrange(MAX), r.randrange(70000), 65536 * r.randrange(30)])
        both('truncate %s %d' % (p, n), lambda b: os.truncate(b + p, n))
    elif k < 62:
        p = r.choice(files); x = r.random(); y = r.random(); d = buf(ln())
        def f(base):
            fd = os.open(base + p, os.O_RDWR)
            try:
                s = os.fstat(fd).st_size
                if s == 0:
                    return 0
                with mmap.mmap(fd, s) as m:
                    o = int(x * s); e = min(s, o + len(d))
                    m[o:e] = d[:e - o]
                    if y < .3:
                        m.flush()
                    return bytes(m[max(0, o - 50):min(s, e + 50)])
            finally:
                os.close(fd)
        both('mmap ' + p, f)
    elif k < 68:
        p = r.choice(files); o = r.randrange(MAX); n = ln(); md = r.choice([3, 3, 1, 0])
        def f(base):
            fd = os.open(base + p, os.O_RDWR)
            try:
                if libc.fallocate(fd, md, o, n) != 0:
                    raise OSError(ctypes.get_errno(), '')
            finally:
                os.close(fd)
        # Do it on the reference only where the tree under test can.
        try:
            f(T); f(R)
        except OSError as e:
            if e.errno not in (errno.EOPNOTSUPP, errno.EINVAL):
                bad += 1; print('MISMATCH seed %d: fallocate %d %s' % (seed, md, e))
    elif k < 76:
        p = r.choice(files); q = r.choice(files) if r.random() < .4 else new()
        both('rename %s %s' % (p, q), lambda b: os.rename(b + p, b + q))
        same = os.path.exists(R + p)    # hard links to one file: rename is a no-op
        if p != q and not same:
            files.remove(p)
        if q not in files:
            files.append(q)
    elif k < 83:
        p = r.choice(files)
        both('unlink ' + p, lambda b: os.unlink(b + p)); files.remove(p)
    elif k < 86:
        p = r.choice(files); q = new()
        both('link %s %s' % (p, q), lambda b: os.link(b + p, b + q)); files.append(q)
    elif k < 88:
        q = new(); t = 't' * r.choice([1, 63, 64, 500, 1000])
        both('symlink ' + q, lambda b: os.symlink(t, b + q))
    elif k < 91:
        q = new(); both('mkdir ' + q, lambda b: os.mkdir(b + q)); dirs.append(q)
    elif k < 92 and len(dirs) > 1:
        q = r.choice(dirs[1:]); both('rmdir ' + q, lambda b: os.rmdir(b + q))
        if not os.path.isdir(R + q):
            dirs.remove(q)
    elif k < 93 and len(dirs) > 1:
        p = r.choice(dirs[1:]); q = new()
        if not q.startswith(p + '/'):
            both('mvdir %s %s' % (p, q), lambda b: os.rename(b + p, b + q))
            f2 = lambda z: q + z[len(p):] if z == p or z.startswith(p + '/') else z
            dirs = [f2(z) for z in dirs]; files = [f2(z) for z in files]
    else:
        p = r.choice(files); o = r.randrange(MAX); n = ln()
        def f(base):
            fd = os.open(base + p, os.O_RDONLY)
            try:
                return os.fstat(fd).st_size, os.pread(fd, n, o)
            finally:
                os.close(fd)
        both('read %s %d+%d' % (p, o, n), f)
print('ops seed %d: %d operations, %d files, %d mismatches' % (seed, count, len(files), bad))
sys.exit(1 if bad else 0)
