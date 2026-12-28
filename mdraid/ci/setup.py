#!/usr/bin/env python3
"""setup.py: from mdraid/ci/plan to the matrices of the jobs."""
import hashlib
import json
import os

REV = {'11': '654655e59c0a07a220db08a3e12954e2dd33b064',
       'trunk': '4e322e2fb639c33c451c8971f6d806dcafef636b'}
TOOLS = {'11': 'netbsd-tools-11-amd64-654655e59c0a',
         'trunk': 'netbsd-tools-gcc-amd64-ck-'
                  'b272467e2d987ddace97a4ac0fdd2d3c9ff529d7'}

h = hashlib.sha256()
for top in ('src', 'tools', 'netbsd/mdraid', 'netbsd/mdassemble'):
    for name in sorted(os.listdir('mdraid/' + top)):
        with open('mdraid/%s/%s' % (top, name), 'rb') as f:
            h.update(name.encode() + b'\0' + f.read())
for name in ('ci/build.sh', 'ci/before.diff', 'tests/round/rw.c',
             'tests/pattern.c', 'tests/hostile.c', 'tests/t_lib.c'):
    with open('mdraid/' + name, 'rb') as f:
        h.update(f.read())
code = h.hexdigest()[:12]

tests, host = [], False
with open('mdraid/ci/plan') as f:
    lines = [x.split() for x in f if x.strip() and x[0] != '#']
for x in lines:
    if x == ['host']:
        host = True
        continue
    bad = x[-1] == 'bad'
    if bad:
        x = x[:-1]
    t = {'kind': x[0], 'tree': x[1], 'kernel': x[2], 'module': x[3],
         'bad': bad, 'name': ' '.join(x[:4] + x[4:]), 'n': len(tests)}
    if x[0] == 'self':
        t.update(args=' '.join(x[4:]), sector='512', debian='')
    else:
        t.update(sector=x[4], debian=x[5], args=x[6], tests=x[7])
    t['key'] = 'mdraid-%s-%s-%s' % (x[1], REV[x[1]][:12], code)
    tests.append(t)
builds = [{'tree': t, 'rev': REV[t], 'tools': TOOLS[t],
           'key': 'mdraid-%s-%s-%s' % (t, REV[t][:12], code)}
          for t in sorted({t['tree'] for t in tests})]
with open(os.environ['GITHUB_OUTPUT'], 'a') as f:
    print('host=' + json.dumps(host), file=f)
    print('build=' + json.dumps(builds), file=f)
    print('test=' + json.dumps(tests), file=f)
