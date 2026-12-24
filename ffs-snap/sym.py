#!/usr/bin/env python3
# sym.py KERNEL < log: backtrace の番地に関数の名前を付ける
import bisect, re, subprocess, sys

t = [l.split() for l in subprocess.run(['nm', '-n', sys.argv[1]], capture_output=True, text=True).stdout.splitlines()]
t = [(int(x[0], 16), x[2]) for x in t if len(x) == 3 and x[1] in 'tT']
a = [x[0] for x in t]
for l in sys.stdin:
    m = re.search(r' at (?:netbsd:)?(ffffffff[0-9a-f]{8})', l)
    if m and t:
        v = int(m.group(1), 16)
        i = bisect.bisect_right(a, v) - 1
        print(f'  {t[i][1]}+{v - a[i]:#x}')
