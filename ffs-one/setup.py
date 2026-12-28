#!/usr/bin/env python3
"""setup.py: read ffs-one/variants and ffs-one/plan, give the matrices of the two jobs."""
import hashlib
import json
import os
import re

base = open('ffs-one/base').read().split()[0]
var = {}
for line in open('ffs-one/variants'):
    m = re.match(r'(\w+)(\+?): *(.*)', line)
    if m:
        var[m[1]] = (m[2], m[3].split())
plan = [l.split() for l in open('ffs-one/plan') if l.strip() and l[0] != '#']
key = {}
progs = ['t/' + x for x in sorted(os.listdir('ffs-one/t')) if x.endswith('.c')]
for v in dict.fromkeys(p[0] for p in plan):
    more, diffs = var[v]
    h = hashlib.sha256((base + more).encode())
    for f in ['build.sh', 'PRTEST'] + ['diffs/%s.diff' % d for d in diffs] + progs:
        h.update(open('ffs-one/' + f, 'rb').read())
    key[v] = h.hexdigest()[:16]
with open(os.environ['GITHUB_OUTPUT'], 'a') as f:
    print('build=' + json.dumps([{'v': v, 'key': k} for v, k in key.items()]), file=f)
    print('test=' + json.dumps([{'v': p[0], 'k': p[1], 't': p[2], 'x': ' '.join(p[3:]), 'key': key[p[0]]}
                                for p in plan]), file=f)
