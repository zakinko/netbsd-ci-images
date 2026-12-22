#!/usr/bin/env python3
# Check a tree left by crashw.py against the acknowledgments: crashck.py DIR ACKS
import json, os, struct, sys

d, acks = sys.argv[1], sys.argv[2]
last, deling = {}, set()
for l in open(acks, errors='replace'):
    try:
        a = json.loads(l)
    except ValueError:
        continue                        # the last line may be cut short
    k = (a['w'], a['f'])
    if a['op'] == 'deling':
        deling.add(k)
    elif k not in last or a['q'] > last[k]['q']:
        last[k] = a
bad = 0
def say(*w):
    global bad
    bad += 1
    if bad <= 15:
        print('   LOST', *w)
for (w, f), a in sorted(last.items()):
    p = '%s/w%d/%s' % (d, w, f)
    name = ('w%d/%s' % (w, f)).encode().ljust(40, b'\0')
    try:
        b = open(p, 'rb').read()
    except FileNotFoundError:
        if a['op'] != 'del' and (w, f) not in deling:
            say(p, 'is gone, promised', a)
        continue
    except OSError as e:
        say(p, e, a); continue
    if a['op'] == 'del':
        say(p, 'came back', a); continue
    if a['op'] in ('new', 'ow') and len(b) != a['n'] * 4096:
        say(p, 'size', len(b), a); continue
    gens = set()
    for i in range(0, len(b), 4096):
        c = b[i:i + 4096]
        if c[:4] != b'H2CK' or c[20:60] != name or c[:2048] != c[2048:]:
            say(p, 'block', i // 4096, 'is not ours', c[:60]); break
        g, n = struct.unpack('<QQ', c[4:20])
        gens.add(g)
        if n != i // 4096:
            say(p, 'block', i // 4096, 'holds block', n); break
        if g < a['gen']:
            say(p, 'block', i // 4096, 'gen', g, 'older than', a); break
    if a['op'] in ('new', 'rn') and len(gens) > 1:
        say(p, 'mixes generations', sorted(gens)[:5], a)
print('%s crashck: %d files promised, %d bad' % ('SAME' if not bad else 'DIFF', len(last), bad))
sys.exit(1 if bad else 0)
