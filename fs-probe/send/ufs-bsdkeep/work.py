# Change files in every way fs/ufs has: work.py <dir> <count> [seed]
import errno, mmap, os, random, sys
top, count = sys.argv[1], int(sys.argv[2])
R = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
full = 0
IOERR = (errno.EIO, errno.EROFS) if os.environ.get('IOERR') else ()
def files():
    o = []
    for d, ds, fs in os.walk(top):
        if '.snap' in ds: ds.remove('.snap')
        ds.sort()
        o += [os.path.join(d, f) for f in sorted(fs) if os.path.isfile(os.path.join(d, f)) and not os.path.islink(os.path.join(d, f))]
    return o
def dirs():
    return [d for d, ds, fs in sorted(os.walk(top)) if '.snap' not in d and 'lost+found' not in d]
L = files()
for n in range(count):
    w = R.choice(('over', 'over', 'mmap', 'mmap', 'append', 'trunc', 'grow', 'rm', 'new', 'new', 'mkdir', 'rename', 'link', 'small', 'sync'))
    try:
        if not L or n % 50 == 0: L = files()
        p = R.choice(L); size = os.path.getsize(p)
        if w == 'over' and size:
            with open(p, 'r+b') as f:
                f.seek(R.randrange(size)); f.write(R.randbytes(R.choice((1, 700, 5000, 70000))))
        elif w == 'mmap' and size:
            with open(p, 'r+b') as f:
                m = mmap.mmap(f.fileno(), size)
                for _ in range(5): m[R.randrange(size)] = R.randrange(256)
                if R.random() < .5: m.flush()
                m.close()
        elif w == 'append':
            with open(p, 'ab') as f: f.write(R.randbytes(R.choice((1, 600, 3000, 40000))))
        elif w == 'small':
            with open(p, 'ab') as f:
                for _ in range(20): f.write(R.randbytes(300)); f.flush()
        elif w == 'trunc': os.truncate(p, R.randrange(size + 1))
        elif w == 'grow': os.truncate(p, size + R.randrange(200000))
        elif w == 'rm': os.unlink(p); L.remove(p)
        elif w == 'new':
            q = os.path.join(R.choice(dirs()), 'w%d' % n)
            with open(q, 'wb') as f: f.write(R.randbytes(R.choice((0, 100, 5000, 100000, 700000))))
            L.append(q)
        elif w == 'mkdir':
            q = os.path.join(R.choice(dirs()), 'wd%d' % n); os.mkdir(q)
            for j in range(R.choice((1, 60))): open(os.path.join(q, 'long-name-to-fill-the-directory-%d' % j), 'w').close()
        elif w == 'rename':
            q = os.path.join(R.choice(dirs()), 'wr%d' % n); os.rename(p, q); L.remove(p); L.append(q)
        elif w == 'link': os.link(p, os.path.join(R.choice(dirs()), 'wl%d' % n))
        elif w == 'sync': os.sync()
    except FileNotFoundError: L = files()
    except OSError as e:
        if e.errno != errno.ENOSPC and e.errno not in IOERR: raise
        full += 1
if full: print('ENOSPC' + ('/EIO/EROFS' if IOERR else ''), full)
