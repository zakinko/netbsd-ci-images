#!/usr/bin/env python3
# Describe a tree one line per path, and compare two such lists.  The same
# file runs on DragonFly, on Linux and over FUSE, so the lists compare.
#   manifest.py make DIR > list
#   manifest.py diff A B [fields] [prefix-to-skip,...]
import hashlib, os, stat, sys

F = ['type', 'mode', 'uid', 'gid', 'nlink', 'size', 'mtime', 'data', 'ino']

def enc(b):
    return ''.join(chr(c) if 33 <= c < 127 and c != 92 else '\\x%02x' % c for c in b)

def one(p):
    try:
        s = os.lstat(p)
    except OSError as e:
        return ['ERR:stat:%d' % e.errno] + ['-'] * 8
    m = s.st_mode
    t = {stat.S_IFDIR: 'd', stat.S_IFREG: 'f', stat.S_IFLNK: 'l',
         stat.S_IFIFO: 'p', stat.S_IFCHR: 'c', stat.S_IFBLK: 'b',
         stat.S_IFSOCK: 's'}.get(stat.S_IFMT(m), '?')
    d = '-'
    try:
        if t == 'f':
            h = hashlib.sha256()
            n = 0
            with open(p, 'rb', 0) as f:
                while True:
                    b = f.read(1 << 20)
                    if not b:
                        break
                    n += len(b)
                    h.update(b)
            d = h.hexdigest()[:32]
            if n != s.st_size:
                d += '!read%d' % n
        elif t == 'l':
            d = enc(os.readlink(p))
        elif t in 'cb':
            d = '%d,%d' % (os.major(s.st_rdev), os.minor(s.st_rdev))
    except OSError as e:
        d = 'ERR:read:%d' % e.errno
    size = s.st_size if t in 'fl' else 0
    # Directory link counts differ by design between file systems.
    nl = s.st_nlink if t != 'd' else 0
    return [t, '%o' % stat.S_IMODE(m), str(s.st_uid), str(s.st_gid), str(nl),
            str(size), str(s.st_mtime_ns // 1000), d, str(s.st_ino)]

def make(root):
    root = os.fsencode(root)
    todo = [b'']
    while todo:
        d = todo.pop()
        try:
            l = os.listdir(os.path.join(root, d) if d else root)
        except OSError as e:
            print('\t'.join([enc(d) + '/', 'ERR:list:%d' % e.errno] + ['-'] * 8))
            continue
        if len(l) != len(set(l)):
            print('\t'.join([enc(d) + '/', 'ERR:dupname'] + ['-'] * 8))
        for n in sorted(l):
            r = os.path.join(d, n) if d else n
            v = one(os.path.join(root, r))
            print('\t'.join([enc(r)] + v))
            if v[0] == 'd':
                todo.append(r)

def load(p):
    r = {}
    for l in open(p):
        l = l.rstrip('\n').split('\t')
        r[l[0]] = l[1:]
    return r

def diff(a, b, fields, skip):
    x, y = load(a), load(b)
    idx = [F.index(f) for f in fields]
    n = 0
    def say(*w):
        nonlocal n
        n += 1
        if n <= 40:
            print('  ', *w)
    for k in sorted(set(x) | set(y)):
        if any(k == s or k.startswith(s + '/') for s in skip):
            continue
        if k not in x:
            say('only in B:', k[:120], y[k])
        elif k not in y:
            say('only in A:', k[:120], x[k])
        else:
            for i in idx:
                if x[k][i] != y[k][i]:
                    say('%s: %s: %s | %s' % (F[i], k[:120], x[k][i][:60], y[k][i][:60]))
    err = sum(1 for v in y.values() if any(w.startswith('ERR') or '!read' in w for w in v))
    print('%s: %d differences, %d vs %d paths, %d unreadable in B [%s]' % (
        'SAME' if n == 0 and err == 0 else 'DIFF', n, len(x), len(y), err, ','.join(fields)))
    return 0 if n == 0 and err == 0 else 1

if sys.argv[1] == 'make':
    make(sys.argv[2])
else:
    f = sys.argv[4].split(',') if len(sys.argv) > 4 and sys.argv[4] else F
    s = sys.argv[5].split(',') if len(sys.argv) > 5 else []
    sys.exit(diff(sys.argv[2], sys.argv[3], f, s))
