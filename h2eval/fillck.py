#!/usr/bin/env python3
# Compare what fill.py was told was written: fillck.py DIR LISTDIR
import glob, hashlib, os, sys
bad = n = 0
g = sys.argv[2] + '/gone'
gone = set(open(g).read().split()) if os.path.exists(g) else set()
for f in glob.glob(sys.argv[2] + '/fill.*.*'):
    for l in open(f):
        a, h = l.split()
        if a in gone:
            continue
        n += 1
        try:
            g = hashlib.sha256(open(sys.argv[1] + '/' + a, 'rb').read()).hexdigest()
        except OSError as x:
            g = str(x)
        if g != h:
            bad += 1
            if bad < 10: print('   LOST', a, g[:80])
print('%s fill: %d accepted files, %d bad' % ('DIFF' if bad else 'SAME', n, bad))
sys.exit(bad != 0)
