#!/usr/bin/python3
"""Run something that is only here encrypted, and encrypt what comes of it.

box.py seal LABEL DIR FILE      pack a directory into a sealed file
box.py open LABEL FILE DIR      check a sealed file and unpack it
box.py run ID NUMBER MINUTES    in a job: open box/in, run its ./main NUMBER

The key comes on standard input. A sealed file is

    "BOX1", 16 bytes of salt, the AES-256-CTR text, HMAC-SHA256

with keys for both made of the key and the salt. The HMAC covers the label
too, so that one file cannot take the place of another, and is checked before
anything is decrypted. The size is rounded up.

./main gets its number and in the environment OUT, a directory that comes back
sealed, SHARE, one that the jobs with a number above 0 get from number 0, and
RES. What it prints goes to OUT/log. Lines "NUMBER PASS" or "NUMBER FAIL" in
RES are all that is shown, with the seconds since the start.
"""
import hashlib, hmac, os, re, signal, shutil, subprocess, sys, tempfile, time

MAGIC = b'BOX1'
ROUND = 1 << 20
PIECE = 1 << 20
LINE = re.compile(rb'[0-9]{1,3} (PASS|FAIL)')

def derive(key, what, salt):
    return hmac.new(key, what + salt, hashlib.sha256).digest()

def crypt(key, salt, args, source, target):
    """Both directions are the same with CTR but for the option."""
    r, w = os.pipe()
    os.write(w, derive(key, b'text', salt).hex().encode() + b'\n')
    os.close(w)
    try:
        subprocess.run(['openssl', 'enc', '-aes-256-ctr', '-nosalt', '-pbkdf2',
                        '-iter', '1', '-pass', 'fd:%d' % r] + args,
                       stdin=source, stdout=target, stderr=subprocess.DEVNULL,
                       pass_fds=(r,), check=True)
    finally:
        os.close(r)

def start_mac(key, salt, label):
    m = hmac.new(derive(key, b'mac', salt), digestmod=hashlib.sha256)
    m.update(len(label).to_bytes(4, 'big') + label.encode())
    return m

def feed(m, f, n):
    while n:
        b = f.read(min(n, PIECE))
        if not b:
            raise ValueError
        m.update(b)
        n -= len(b)

def seal(key, label, top, name, sudo=()):
    salt = os.urandom(16)
    with tempfile.TemporaryFile() as plain, open(name, 'w+b') as out:
        plain.write(bytes(8))
        plain.flush()
        subprocess.run([*sudo, 'tar', '-czf', '-', '-C', top, '.'],
                       stdout=plain, stderr=subprocess.DEVNULL, check=False)
        n = os.lseek(plain.fileno(), 0, os.SEEK_END)
        plain.truncate(-(-n // ROUND) * ROUND)
        plain.seek(0)
        plain.write((n - 8).to_bytes(8, 'big'))
        plain.flush()
        plain.seek(0)
        out.write(MAGIC + salt)
        out.flush()
        crypt(key, salt, ['-e'], plain, out)
        n = out.seek(0, os.SEEK_END)
        out.seek(0)
        m = start_mac(key, salt, label)
        feed(m, out, n)
        out.write(m.digest())

def unseal(key, label, name, top):
    with open(name, 'rb') as f, tempfile.TemporaryFile() as text, \
            tempfile.TemporaryFile() as plain:
        n = f.seek(0, os.SEEK_END) - 32
        f.seek(0)
        head = f.read(20)
        if n < 20 + ROUND or head[:4] != MAGIC:
            raise ValueError
        salt = head[4:]
        m = start_mac(key, salt, label)
        f.seek(0)
        feed(m, f, n)
        if not hmac.compare_digest(m.digest(), f.read()):
            raise ValueError
        f.seek(20)
        shutil.copyfileobj(f, text, PIECE)
        text.truncate(n - 20)
        text.seek(0)
        crypt(key, salt, ['-d'], text, plain)
        plain.seek(0)
        size = int.from_bytes(plain.read(8), 'big')
        if size > n - 28:
            raise ValueError
        plain.truncate(size + 8)
        os.lseek(plain.fileno(), 8, os.SEEK_SET)
        os.makedirs(top, exist_ok=True)
        subprocess.run(['tar', '-xzf', '-', '-C', top], stdin=plain,
                       stderr=subprocess.DEVNULL, check=True)

class Results:
    """Shows what is allowed to be seen of a file, as it grows"""
    def __init__(self, name):
        self.name, self.start = name, time.time()
        self.at = self.passed = self.failed = self.other = 0

    def show(self):
        with open(self.name, 'rb') as f:
            f.seek(self.at)
            b = f.read()
        b = b[:b.rfind(b'\n') + 1]
        self.at += len(b)
        for line in b.splitlines():
            if not LINE.fullmatch(line):
                self.other += 1
                continue
            self.failed += line.endswith(b'FAIL')
            self.passed += line.endswith(b'PASS')
            print(line.decode(), int(time.time() - self.start), flush=True)

def inside(env, args):
    """The command in a PID namespace: all it has started ends with it."""
    return ['sudo', '-n', 'env', '-i'] + ['%s=%s' % x for x in env.items()] + \
        ['unshare', '--pid', '--fork', '--kill-child', '--mount-proc',
         'setpriv', '--reuid=%d' % os.getuid(), '--regid=%d' % os.getgid(),
         '--init-groups'] + args

def kill_tree(pid):
    """Its first process may not get the signals that sudo passes on."""
    kids, todo, found = {}, [pid], []
    t = subprocess.run(['ps', '-eo', 'pid=,ppid='], stdout=subprocess.PIPE)
    for line in t.stdout.splitlines():
        p, parent = map(int, line.split())
        kids.setdefault(parent, []).append(p)
    while todo:
        found.append(todo.pop())
        todo += kids.get(found[-1], [])
    subprocess.run(['sudo', '-n', 'kill', '-KILL'] + list(map(str, found)),
                   stderr=subprocess.DEVNULL)

def main_job(work, number, minutes):
    d = {n: os.path.join(work, n) for n in ('in', 'out', 'share', 'res')}
    open(d['res'], 'w').close()
    env = dict(PATH=os.environ['PATH'], HOME=work, LANG='C', OUT=d['out'],
               SHARE=d['share'], RES=d['res'])
    r = Results(d['res'])
    with open(os.path.join(d['out'], 'log'), 'wb') as log:
        p = subprocess.Popen(inside(env, ['sh', './main', str(number)]),
                             cwd=d['in'], stdin=subprocess.DEVNULL,
                             stdout=log, stderr=log, start_new_session=True)
        try:
            end = time.time() + 60 * minutes
            while p.poll() is None and time.time() < end:
                time.sleep(1)
                r.show()
            late = p.poll() is None
        finally:
            if p.poll() is None:
                kill_tree(p.pid)
            p.wait()
    r.show()
    print('exit %d%s, %d PASS, %d FAIL, %d hidden, %d s' %
          (p.returncode, ' late' if late else '', r.passed, r.failed, r.other,
           time.time() - r.start), flush=True)
    return p.returncode == 0 and not late and not r.failed

def job(key, ident, number, minutes):
    run = os.environ['GITHUB_RUN_ID']
    work = tempfile.mkdtemp(dir=os.environ['RUNNER_TEMP'])
    for n in 'out', 'share':
        os.mkdir(os.path.join(work, n))
    unseal(key, 'in/' + ident, 'box/in', os.path.join(work, 'in'))
    if number and os.path.exists('s/r'):
        unseal(key, 'share/%s/%s' % (ident, run), 's/r',
               os.path.join(work, 'share'))
    os.mkdir('sealed')
    try:
        ok = main_job(work, number, minutes)
    finally:
        seal(key, 'out/%s/%s/%d' % (ident, run, number),
             os.path.join(work, 'out'), 'sealed/r', ('sudo',))
        if not number:
            os.mkdir('share')
            seal(key, 'share/%s/%s' % (ident, run),
                 os.path.join(work, 'share'), 'share/r', ('sudo',))
        subprocess.run(['sudo', 'rm', '-rf', work], stderr=subprocess.DEVNULL)
    return ok

def main():
    signal.signal(signal.SIGTERM, lambda *a: sys.exit(1))
    key = sys.stdin.buffer.read().strip()
    if len(key) != 64:
        return 'no key'
    what, a = sys.argv[1], sys.argv[2:]
    if what == 'seal':
        seal(key, *a)
    elif what == 'open':
        unseal(key, *a)
    elif what == 'run':
        return 0 if job(key, a[0], int(a[1]), int(a[2])) else 1

try:
    r = main()
except Exception as e:
    # Its text may have names in it.
    r = 'stopped by ' + type(e).__name__
sys.exit(r)
