#!/usr/bin/env python3
# Write random files until the volume refuses: fill.py DIR WORKER TAG LISTDIR
import errno, hashlib, os, random, sys
d, w, tag = sys.argv[1], int(sys.argv[2]), sys.argv[3]
r = random.Random('%s%d' % (tag, w)); n = e = 0
out = open('%s/fill.%s.%d' % (sys.argv[4], tag, w), 'w')
miss = 0
errs = {}
def no(what, x):
    global miss
    miss += 1
    k = what + ':' + errno.errorcode[x.errno]
    errs[k] = errs.get(k, 0) + 1
while miss < 12:
    p = '%s/%s%d.%d' % (d, tag, w, n); n += 1
    b = r.randbytes(r.choice([100, 5000, 70000, 1000000, 8000000]))
    try:
        fd = os.open(p, os.O_WRONLY | os.O_CREAT)
    except OSError as x:
        no('open', x); continue
    ok = True
    try:
        q = 0
        while q < len(b):
            q += os.write(fd, b[q:])
    except OSError as x:
        ok = False; no('write', x)
    if ok and n % 4 == 0:
        try:
            os.fsync(fd)
        except OSError as x:
            ok = False; no('fsync', x)
    try:
        os.close(fd)
    except OSError as x:
        ok = False; no('close', x)
    if ok:
        out.write('%s %s\n' % (os.path.basename(p), hashlib.sha256(b).hexdigest())); e += 1
print('filler %d: %d files accepted, refusals %s' % (w, e, errs))
