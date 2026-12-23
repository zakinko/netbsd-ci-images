# The same workflow for a branch of another repository, where it cannot be
# started by hand: a push that changes run/<name> starts it.
#   mkpub.py <src.yml> <dst.yml> <branch> <name> [input=value]...
import re, sys
s = open(sys.argv[1]).read(); branch, name = sys.argv[3:5]; v = dict(a.split('=', 1) for a in sys.argv[5:])
m = re.search(r'^on:\n(?:[ \t].*\n)+', s, re.M)
d = dict(re.findall(r"^      (\w+): \{.*?default: '([^']*)'", m.group(0), re.M)); d.update(v)
s = s[:m.start()] + f"on:\n  push:\n    branches: [{branch}]\n    paths: ['run/{name}']\n" + s[m.end():]
for k, x in d.items():
    s = s.replace('${{ inputs.%s }}' % k, x)
    # not '' inside a quoted scalar: false compares equal to it
    s = re.sub(r'inputs\.%s\b' % k, 'false' if x == '' else x if x.isdigit() else "'%s'" % x, s)
assert 'inputs.' not in s, re.findall(r'.*inputs\..*', s)
s = re.sub(r'^( +if: )(?!\$)(.*)$', r'\1${{ \2 }}', s, flags=re.M)
s = re.sub(r'retention-days: \d+', 'retention-days: 5', s)
open(sys.argv[2], 'w').write(s)
