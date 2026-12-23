# A dm table of /dev/vda that fails at some places:
#   faulttab.py <image> <write|read> < "sector count" lines, or "all"
import os, sys
n = os.path.getsize(sys.argv[1]) // 512
what = 'error_%ss' % sys.argv[2]
t = sys.stdin.read()
bad = [(0, n)] if t.strip() == 'all' else sorted({tuple(map(int, l.split())) for l in t.splitlines()})
at = 0
def linear(to):
    if to > at: print(at, to - at, 'linear /dev/vda', at)
for s, c in bad:
    e = min(s + c, n)
    if e <= at: continue
    s = max(s, at); linear(s)
    print(s, e - s, 'flakey /dev/vda', s, 0, 100000, 1, what); at = e
linear(n)
