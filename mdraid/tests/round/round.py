#!/usr/bin/env python3
"""Linux and FreeBSD take turns with the same disks.

    round.py directory [seed [rounds [regex ...]]]

disks.py keeps the disks, and both guests are connected to them all the time;
only one has the array running.  See the README beside this for what has to be
in the guests.  After every turn the contents are compared with what may be
there, counting what a disk may lose in a power cut.  Whenever Linux has the
array it brings the copies in line, its "check" must find no mismatch, and the
contents must be the same without any one member.
"""

import os, random, re, socket, subprocess, sys, time

top = sys.argv[1]
seed = int(sys.argv[2]) if len(sys.argv) > 2 else 1
nround = int(sys.argv[3]) if len(sys.argv) > 3 else 1
only = '|'.join(sys.argv[4:])
rnd = random.Random(seed)
SSH = ['ssh', '-q', '-i', top + '/guestkey', '-o', 'IdentitiesOnly=yes',
       '-o', 'StrictHostKeyChecking=no', '-o', 'UserKnownHostsFile=/dev/null',
       '-o', 'ControlMaster=auto', '-o', 'ControlPersist=600',
       '-o', 'ControlPath=' + top + '/ssh-%r']
GUESTS = {'linux': (22941, 'debian'), 'bsd': (22942, 'root'),
          'netbsd': (22943, 'root')}
M64 = (1 << 64) - 1
NDISKS = 5
START = 6       # kern.geom.raid.start_timeout
# What the class is called: a kernel with geom_raid built in needs a copy.
CLASS = os.environ.get('GRAID', 'raid')


class Bad(Exception):
    pass


class Refused(Exception):
    pass


def log(*a):
    with open(top + '/round.log', 'a') as f:
        print(time.strftime('%H:%M:%S'), *a, file=f)


def sh(guest, script, ok=False, timeout=600):
    port, user = GUESTS[guest]
    if guest == 'netbsd':
        script = 'PATH=$PATH:/sbin:/usr/sbin\n' + script
    cmd = SSH + ['-p', str(port), user + '@127.0.0.1',
                 'sudo sh -s' if guest == 'linux' else 'sh -s']
    r = subprocess.run(cmd, input=script,
                       stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, text=True, timeout=timeout)
    script = script.replace(LIB, '')
    log(guest, '<', script.strip().replace('\n', '; '))
    log(guest, '=', r.returncode, r.stdout.strip()[:2000])
    if r.returncode == 255:
        raise SystemExit(guest + ' is gone')
    if r.returncode and not ok:
        raise Bad('%s: %s: %s' % (guest, script.strip()[:200],
                                  r.stdout.strip()[-400:]))
    return r.stdout.strip()


class Disks:
    def __init__(self):
        self.s = socket.socket(socket.AF_UNIX)
        self.s.connect(top + '/disks.ctl')
        self.f = self.s.makefile('rw')

    def __call__(self, *a):
        self.f.write(' '.join(map(str, a)) + '\n')
        self.f.flush()
        r = self.f.readline().strip()
        log('disks', a, r)
        return r

    def nwrites(self):
        return [int(x.split('/')[0]) for x in self('count').split()]


disks = Disks()


def prng(x):
    while True:
        x = (x + 0x9e3779b97f4a7c15) & M64
        z = x
        z = ((z ^ z >> 30) * 0xbf58476d1ce4e5b9) & M64
        z = ((z ^ z >> 27) * 0x94d049bb133111eb) & M64
        yield z ^ z >> 31


class Model:
    """For each sector the tags that may be there, the newest last."""

    def __init__(self, size, tag):
        self.may = [(tag,)] * size
        self.seen = {}

    def wrote(self, tag, nthread, nwrite, result, cut):
        """What rw.c did, by its output."""
        size = len(self.may)
        part = size // nthread // 8 * 8
        # The guest does not go down with the disks.  The last flush may have
        # reached only one of them, and Linux says it was done.
        if cut:
            result = [(d, max(0, f - 1), e) for d, f, e in result]
        for t in range(nthread):
            done, flushed, error = result[t]
            first, base = part * t, tag << 32 | t << 24
            p = prng(base)
            loose = set()
            for i in range(min(nwrite, done + (error != 0))):
                n = 8 * (1 + next(p) % 16)
                off = first + 8 * (next(p) % ((part - n) // 8 + 1))
                sure = not cut and i < done
                for s in range(off, off + n):
                    self.may[s] = (base + i,) if sure else \
                        self.may[s] + (base + i,)
                    loose.add(s)
                if i < done and (i + 1) % 8 == 0 and (i + 1) // 8 <= flushed:
                    for s in loose:
                        self.may[s] = self.may[s][-1:]
                    loose = set()

    def compare(self, text, who, lost=lambda s: False, pin=True):
        """Sectors that are lost may have anything, but the same for the next
        one that reads; returns how many differ.  Without pin, those that were
        being written when the power went may still have any of these."""
        s = ndiff = nchanged = 0
        for line in text.split('\n'):
            n, tag = line.split()
            tag = int(tag, 16)
            for i in range(s, s + int(n)):
                if tag not in self.may[i]:
                    if not lost(i):
                        raise Bad('%s: sector %d has %x, not %s' % (
                            who, i, tag, ' or '.join('%x' % x
                                                     for x in self.may[i])))
                    ndiff += 1
                if not pin and len(self.may[i]) > 1 and tag in self.may[i]:
                    self.seen[i] = tag
                    continue
                self.may[i] = (tag,)
                nchanged += self.seen.pop(i, tag) != tag
            s += int(n)
        if s != len(self.may):
            raise Bad('%s: size %d, not %d' % (who, s, len(self.may)))
        if nchanged:
            log('%s: %d sectors changed that were being written' % (
                who, nchanged))
        return ndiff


tags = iter(range(1, 1 << 30))
RW = {'linux': '/home/debian/rw', 'bsd': '/root/rw', 'netbsd': '/root/rw'}
LIB = r'''
M=/dev/md78 S=/sys/block/md78/md
idle() {	# [action that must have been the last]
	i=0
	while [ $i -lt 1500 ]; do
		[ -e $S/sync_action ] || return 0
		case $(cat $S/resync_start) in none|18446744073709551615)
			[ $(cat $S/sync_action) = idle ] &&
			    [ "${1:-$(cat $S/last_sync_action)}" = \
			    "$(cat $S/last_sync_action)" ] && return 0;;
		esac
		sleep 0.2; i=$((i + 1))
	done
	echo "sync does not end: $(cat $S/sync_action)"; exit 1
}
stop() {
	udevadm settle
	for i in 1 2 3 4 5 6 7 8 9 10; do
		[ -e $S/array_state ] || return 0
		mdadm --stop $M >/dev/null 2>&1; sleep 0.2
	done
	echo "cannot stop"; exit 1
}
'''


class Linux:
    name = 'linux'
    dev = '/dev/md78'

    def disk(self, i):
        if not hasattr(self, 'names'):
            out = sh('linux', '''cd /sys/block
for d in sd*; do echo $d $(basename $(readlink $d/device)); done''')
            self.names = {int(x.split(':')[2]): '/dev/' + x.split()[0]
                          for x in out.split('\n')}
        return self.names[i]

    def sh(self, s, ok=False):
        return sh('linux', LIB + s, ok)

    def start(self, a, without=(), readonly=False, resync=True, force=False):
        d = ' '.join(self.disk(i) for i in range(a.n) if i not in without)
        slow = '' if resync else '''
echo 1000 > /proc/sys/dev/raid/speed_limit_max
echo 100 > /proc/sys/dev/raid/speed_limit_min
'''
        self.sh(slow + '''
for d in %s; do blockdev --flushbufs $d; done
mdadm --assemble $M --run %s %s %s 2>&1
case $(cat $S/array_state) in inactive|clear|'') exit 1;; esac
udevadm settle
%s
''' % (d, '--readonly' if readonly else '', '--force' if force else '', d,
            '' if readonly else 'mdadm --readwrite $M 2>&1; true'))

    def stop(self):
        self.sh('''stop
echo 200000 > /proc/sys/dev/raid/speed_limit_max
echo 100000 > /proc/sys/dev/raid/speed_limit_min
''')

    def verify(self, a, degraded=0):
        """The array is running; leaves it stopped."""
        # Until the resync is over Linux may read a sector from one member now
        # and from another later.  See members.py.
        a.model.compare(self.read(a), 'linux', pin=False)
        if a.level in ('0', 'linear'):
            self.stop()
            return
        self.sh('''
echo 200000 > /proc/sys/dev/raid/speed_limit_max
echo 100000 > /proc/sys/dev/raid/speed_limit_min
idle
''')
        a.model.compare(self.read(a), 'linux after the resync')
        n = self.sh('cat $S/degraded')
        if n != str(degraded):
            raise Bad('linux: degraded %s, not %s' % (n, degraded))
        if degraded and a.level == '5':
            self.stop()     # no parity to check
            return
        self.sh('''
echo check > $S/sync_action
idle check
[ $(cat $S/mismatch_cnt) = 0 ] || {
	echo "mismatch_cnt $(cat $S/mismatch_cnt)"; exit 1; }
''')
        members = [i for i in range(a.n) if 'in_sync' in self.sh(
            'cat $S/dev-%s/state 2>&1; true'
            % os.path.basename(self.disk(i)))]
        self.stop()
        if len(members) < a.need + 1:
            return
        for i in members:
            out = [j for j in range(a.n) if j not in members or j == i]
            self.start(a, out, readonly=True)
            a.model.compare(self.read(a), 'linux without %d' % i)
            self.stop()

    def read(self, a):
        return sh('linux', RW['linux'] + ' read ' + self.dev)

    def clean(self, a):
        """Was the array left clean?  It is not running."""
        if a.level in ('0', 'linear'):
            return
        self.start(a, readonly=True)
        s = self.sh('cat $S/resync_start')
        self.stop()
        if s not in ('none', '18446744073709551615'):
            raise Bad('linux: not clean, would resync from ' + s)

    def progress(self, what, maybe_over=False):
        now, done = self.sh('cat $S/sync_action $S/sync_completed').split(
            '\n')
        if now == 'idle' and maybe_over:
            return 'its end'
        if now != what:
            raise Bad('linux: %s, not %s' % (now, what))
        return done


class BSD:
    name = 'bsd'
    dev = None

    def disk(self, i):
        if not hasattr(self, 'names'):
            self.names = {int(t): d for t, d in re.findall(
                r'target (\d+) lun 0 .*\b(da\d+)\b',
                sh('bsd', 'camcontrol devlist'))}
        return self.names[i]

    def start(self, a, write=True, without=(), expect=True, ndisks=None,
              degraded=False):
        n = a.n if ndisks is None else ndisks
        for i in without:
            disks('fail', i, 'r')
        out = sh('bsd', '''
for x in write=%d write_degraded=%d; do
	sysctl kern.geom.%s.linux.$x >/dev/null
done
dmesg -c >/dev/null
for d in %s; do true > /dev/$d; done
i=0
while [ $i -lt %d ]; do
	[ -e /dev/raid ] && ls /dev/raid/* && break
	sleep 0.5; i=$((i + 1))
done
dmesg | grep -v 'CAM\\|SCSI\\|Retry\\|cdb\\|:da[0-9]' | tail -20
''' % (write, degraded, CLASS, ' '.join(self.disk(i) for i in range(n)),
            START * 5 if expect else START * 3), ok=True)
        for i in without:
            disks('heal', i)
        m = re.search(r'^/dev/raid/\S+', out, re.M)
        self.dev = m and m.group(0)
        if self.dev is None:
            why = re.search(r'not started: (.*)', out)
            why = why.group(1) if why else out
            self.stop()
            if expect:
                raise Bad('bsd: not started: ' + why)
            raise Refused(why)
        if not expect:
            raise Bad('bsd: started, should have been refused')

    def stop(self):
        sh('bsd', 'C=' + CLASS + '''
i=0
while [ $i -lt 20 ]; do
	n=$(geom $C list -a 2>/dev/null | awk '/^Geom name: Linux/{print $3}')
	[ -z "$n" ] && exit 0
	for x in $n; do geom $C stop -f $x; done
	sleep 0.3; i=$((i + 1))
done
echo cannot stop; exit 1
''')

    def timeouts(self):
        """Of SCSI commands.  There are none unless disks.py leaves a request
        without an answer."""
        return int(sh('bsd', 'sysctl -n dev.vtscsi.0.scsi_cmd_timeouts'))

    def verify(self, a, lost=()):
        a.model.compare(self.read(a, lost), 'bsd',
                        lambda s: s // 8 * 8 in lost)

    def read(self, a, lost=()):
        return sh('bsd', ' '.join([RW['bsd'], 'read', self.dev] +
                                  [str(s) for s in lost]))

    def lost(self):
        """In how many places data has been lost when the resync is over or has
        stopped, and whether it has only stopped.  None while it goes on: a
        member that fails then leaves the rest out of sync."""
        s = sh('bsd', 'dmesg')
        m = re.search(r'Resync over, .*: (\d+)\.', s)
        if m:
            return int(m.group(1)), False
        if 'Resync stopped' not in s:
            return 0, False
        return s.count('is lost until it is written'), True

    def resyncing(self):
        """Nothing if not, otherwise how far it is, if that is shown."""
        s = self.states()
        m = re.search(r'RESYNC \d+%|RESYNC|STALE|NONE|\bSUBOPTIMAL', s)
        return m and m.group(0)

    def readonly(self, a):
        """It has to have been started so."""
        r = sh('bsd', '%s write %s 1 1 1 2>&1; dmesg | grep GEOM_RAID' % (
            RW['bsd'], self.dev))
        if 'read-only' not in r or 'Read-only' not in r:
            raise Bad('bsd: not read-only: ' + r)

    def states(self):
        return sh('bsd', 'geom ' + CLASS + " list | awk '/^ *Subdisks:|^ *State:/' | "
                  "head -3")


    def fail(self, a, i):
        """Without an error of the disk."""
        sh('bsd', 'geom %s fail $(geom %s list -a | awk \'/^Geom name: Linux/'
           '{print $3}\') %s' % (CLASS, CLASS, self.disk(i)))

    def often(self, on):
        """Record the progress of a resync after every two megabytes, not
        every 1024."""
        sh('bsd', 'sysctl kern.geom.%s.raid1.rebuild_meta_update=%d' % (
            CLASS, 2 if on else 1024))


class NetBSD:
    """The dm target; what it refuses it refuses at once."""
    name = 'netbsd'
    dev = '/dev/mapper/rmd'

    def disk(self, i):
        return '/dev/sd%dd' % i

    def start(self, a, write=True, without=(), expect=True, ndisks=None,
              degraded=False):
        n = a.n if ndisks is None else ndisks
        out = sh('netbsd', '''
/root/mdassemble -%s -c md %s 2>&1 && exit 0
dmesg | grep mdraid | tail -3
''' % ('d' if degraded else 'w', ' '.join(
            self.disk(i) for i in range(n) if i not in without)) if write else
            '/root/mdassemble -c md ' + ' '.join(
                self.disk(i) for i in range(n) if i not in without),
            ok=True)
        if not re.search(r'^\d+ \d+ mdraid ', out, re.M):
            why = re.search(r'^# \S+: (.*?):? /dev|not started: (.*)', out,
                            re.M)
            why = (why.group(1) or why.group(2)) if why else out
            if expect:
                raise Bad('netbsd: not started: ' + why)
            raise Refused(why)
        if not expect:
            raise Bad('netbsd: started, should have been refused')

    def stop(self):
        sh('netbsd', '''
[ -e /dev/mapper/md ] || dmsetup info md >/dev/null 2>&1 || exit 0
i=0
until dmsetup remove md >/dev/null 2>&1; do
	i=$((i + 1)); [ $i -lt 50 ] || { echo cannot stop; exit 1; }
	sleep 0.2
done
''')

    def timeouts(self):
        return 0

    def verify(self, a, lost=()):
        a.model.compare(self.read(a, lost), 'netbsd',
                        lambda s: s // 8 * 8 in lost)

    def read(self, a, lost=()):
        return sh('netbsd', ' '.join([RW['netbsd'], 'read', self.dev] +
                                     [str(s) for s in lost]))

    def lost(self):
        m = re.search(r'(resync|not-in-sync) (\d+)/(\d+) lost (\d+)',
                      self.states())
        if not m:
            return 0, False
        if m.group(2) == m.group(3):
            return int(m.group(4)), False
        if 'resync stopped' not in sh('netbsd', 'dmesg | tail -3'):
            return 0, False
        return int(m.group(4)), True

    def resyncing(self):
        s = self.states()
        return None if ' in-sync' in s else s.split('clean ')[-1].split(
            'dirty ')[-1]

    def readonly(self, a):
        r = sh('netbsd', '%s write %s 1 1 1 2>&1' % (RW['netbsd'], self.dev))
        if not r.startswith('0 0 30'):      # EROFS
            raise Bad('netbsd: not read-only: ' + r)

    def states(self):
        return sh('netbsd', 'dmsetup status md')

    def often(self, on):
        pass


linux = Linux()
bsd = NetBSD() if os.environ.get('BSD') == 'netbsd' else BSD()


class Array:
    def __init__(self, level, n, meta='1.2', bitmap=False, args='', left=()):
        """left: roles that are missing from the start"""
        self.level, self.n, self.meta, self.bitmap = level, n, meta, bitmap
        self.notes = []
        self.args = args.split()
        self.need = {'1': 1, '5': n - 1, '6': n - 2}.get(level, n)
        disks('on')
        disks('zero')
        bm = ''
        if level not in ('0', 'linear'):
            bm = '--bitmap=internal --bitmap-chunk=64K' if bitmap else \
                '--bitmap=none'
        d = ' '.join('missing' if i in left else linux.disk(i)
                     for i in range(n))
        size = linux.sh('''
mdadm --create $M --run --force -e %s -l %s -n %d %s %s %s 2>&1 >/dev/null
udevadm settle
idle
''' % (meta, level, n, bm, args, d) + '%s fill $M 0' % RW['linux'])
        self.model = Model(int(size.split()[-1]), 0)
        linux.sh('idle')
        linux.stop()

    def holder(self, s):
        """6.5: the role that has this sector of a RAID5"""
        chunk = int(self.args[self.args.index('-c') + 1]) * 2
        how = self.args[self.args.index('-p') + 1] if '-p' in self.args \
            else 'left-symmetric'
        row, i = divmod(s // chunk, self.n - 1)
        parity = row % self.n
        if how.startswith('left'):
            parity = self.n - 1 - parity
        if how.endswith('-symmetric'):
            return (parity + 1 + i) % self.n
        return i + (i >= parity)

    def place(self, s):
        """6.5: where this sector is on its member, and who has the parity"""
        chunk = int(self.args[self.args.index('-c') + 1]) * 2
        row = s // chunk // (self.n - 1)
        used = {self.holder((row * (self.n - 1) + i) * chunk)
                for i in range(self.n - 1)}
        return row * chunk + s % chunk, (set(range(self.n)) - used).pop()

    def offset(self, i):
        """Where the data begins on member i"""
        m = re.search(r'Data Offset : (\d+) sectors', linux.sh(
            'mdadm --examine ' + linux.disk(i)))
        return int(m.group(1)) if m else 0

    def put(self, os_, s):
        """Write 8 sectors."""
        tag = next(tags)
        sh(os_.name, '%s put %s %d %d' % (RW[os_.name], os_.dev, tag, s))
        for i in range(s, s + 8):
            self.model.may[i] = (tag << 32,)

    def write(self, os_, nwrite=60, nthread=4, ms=0, during=None, cut=False,
              errors=False, flush=True):
        """Write; during() is called in the middle, flush is for the end."""
        tag = next(tags)
        cmd = '%s write %s %d %d %d %d%s' % (
            RW[os_.name], os_.dev, tag, nthread, nwrite, ms,
            '' if flush else ' noflush')
        port, user = GUESTS[os_.name]
        p = subprocess.Popen(SSH + ['-p', str(port), user + '@127.0.0.1',
                                    'sudo ' * (os_ is linux) + cmd],
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             text=True)
        if during:
            during()
        text = p.communicate(timeout=900)[0]
        log(os_.name, cmd, text.split())
        result = [tuple(map(int, x.split())) for x in
                  text.strip().split('\n') if re.match(r'\d+ \d+ \d+$', x)]
        if len(result) != nthread:
            raise Bad('%s: write: %s' % (os_.name, text))
        failed = [x[2] for x in result if x[2]]
        if failed and not cut and not errors:
            raise Bad('%s: write error %s' % (os_.name, failed))
        self.model.wrote(tag, nthread, nwrite, result, cut)
        return sum(x[0] for x in result)

    def cut(self, os_, **kw):
        """Power goes while os_ writes.  Afterwards nothing runs there."""
        disks('slow', rnd.randrange(self.n), rnd.choice((0, 5, 30)))

        def now():
            # A slow guest may not have begun, and the array is still clean.
            for _ in range(200):
                if any(disks.nwrites()):
                    break
                time.sleep(0.1)
            time.sleep(0.8 + rnd.random() * 2)
            disks('cut', rnd.randrange(1 << 30))
        disks('count')
        n = self.write(os_, nwrite=100000, during=now, cut=True, **kw)
        os_.stop()
        disks('on')
        for i in range(self.n):
            disks('heal', i)
        return n


# Each of these is one line of the table.

def t_clean(a):
    """clean, back and forth"""
    for _ in range(3):
        bsd.start(a)
        bsd.verify(a)
        a.write(bsd)
        bsd.verify(a)
        bsd.stop()
        linux.clean(a)
        linux.start(a)
        a.write(linux)
        linux.verify(a)


def t_nowrite(a):
    """FreeBSD reads only: not a single write may reach a disk"""
    for write in (False, True):
        disks('count')
        bsd.start(a, write=write)
        bsd.verify(a)
        bsd.stop()
        n = disks.nwrites()
        if any(n):
            raise Bad('bsd: wrote %s' % n)
    linux.start(a)
    linux.verify(a)


def t_nowrite_dirty(a):
    """the same after Linux was cut off"""
    linux.start(a)
    a.cut(linux)
    t_nowrite(a)


def t_cut_linux(a):
    """power cut while Linux writes, FreeBSD goes on"""
    for _ in range(2):
        linux.start(a)
        a.cut(linux)
        bsd.start(a)
        bsd.verify(a)
        a.write(bsd)
        bsd.verify(a)
        bsd.stop()
        linux.start(a)
        linux.verify(a)


def t_cut_bsd(a):
    """power cut while FreeBSD writes, Linux goes on"""
    for _ in range(2):
        bsd.start(a)
        bsd.verify(a)
        a.cut(bsd)
        linux.start(a)
        a.write(linux)
        linux.verify(a)


def t_cut_both(a):
    """one power cut after the other, on either side"""
    for i in range(4):
        o = rnd.choice((linux, bsd))
        o.start(a)
        if o is bsd:
            bsd.verify(a)
        a.cut(o)
    linux.start(a)
    linux.verify(a)


def t_resync_linux(a):
    """Linux is stopped or cut off in a resync, FreeBSD goes on"""
    linux.start(a)
    a.cut(linux)
    linux.start(a, resync=False)
    a.write(linux, 20)
    time.sleep(2)
    how = rnd.choice(('stopped', 'cut off'))
    a.notes.append('%s at %s' % (how, linux.progress(
        'resync', a.bitmap)))   # with a bitmap there is little to do
    if how == 'cut off':
        a.cut(linux)
    else:
        linux.stop()
    bsd.start(a)
    bsd.verify(a)
    a.write(bsd)
    bsd.verify(a)
    bsd.stop()
    linux.start(a)
    linux.verify(a)


def t_resync_bsd(a):
    """FreeBSD is stopped or cut off in a resync, Linux goes on"""
    for how in ('stop', 'cut'):
        bsd.start(a)
        a.cut(bsd)
        bsd.often(True)
        bsd.start(a)
        for i in range(a.n):
            disks('slow', i, 60 if a.level == '5' else 400)
            disks('slowread', i, 40 if a.level == '5' else 0)
        a.write(bsd, 2)
        time.sleep(3)
        s = bsd.resyncing()
        if not s:
            raise Bad('bsd: no resync to interrupt: ' + bsd.states())
        if how == 'stop':
            bsd.stop()
        else:
            a.cut(bsd)
        for i in range(a.n):
            disks('heal', i)
        linux.start(a, readonly=True)
        a.notes.append('%s at %s, Linux starts from %s' % (
            how, s, linux.sh('cat $S/resync_start')))
        linux.sh('mdadm --examine %s %s' % (linux.disk(0), linux.disk(1)))
        linux.stop()
        bsd.often(False)
        linux.start(a)
        linux.verify(a)


def t_resync_done(a):
    """FreeBSD finishes the resync, Linux finds nothing to do"""
    bsd.start(a)
    a.cut(bsd)
    bsd.start(a)
    # Long enough for the resync to end while the array is dirty.
    a.write(bsd, 100, ms=rnd.choice((0, 50)))
    for _ in range(100):
        time.sleep(2)
        if not bsd.resyncing():
            break
    else:
        raise Bad('bsd: resync does not end: ' + bsd.states())
    a.write(bsd, 20)
    bsd.stop()
    linux.clean(a)
    linux.start(a)
    linux.verify(a)


def t_rebuild_linux(a):
    """Linux is stopped while it rebuilds a member: FreeBSD only reads

    With 0.90 such a member is a spare like any other and Linux begins again.
    FreeBSD does not see a difference and writes."""
    i = rnd.randrange(a.n)
    linux.start(a)
    d = linux.disk(i)
    linux.sh('''mdadm $M --fail %s 2>&1; sleep 0.5; mdadm $M --remove %s 2>&1
mdadm --zero-superblock %s; echo 400 > /proc/sys/dev/raid/speed_limit_max
echo 100 > /proc/sys/dev/raid/speed_limit_min
mdadm $M --add %s 2>&1; sleep 3
''' % (d, d, d, d))
    a.notes.append('stopped at ' + linux.progress('recover'))
    a.write(linux, 20)
    linux.stop()
    disks('count')
    bsd.start(a)
    bsd.verify(a)
    if a.meta == '0.90' and a.level != '5':
        a.write(bsd)
        bsd.verify(a)
        bsd.stop()
    else:
        bsd.readonly(a)
        bsd.stop()
        if any(disks.nwrites()):
            raise Bad('bsd: wrote')
    linux.start(a)
    linux.verify(a)


def t_check_linux(a):
    """Linux is stopped or cut off in a check or repair"""
    for what in ('check', 'repair'):
        linux.start(a)
        linux.sh('''idle
echo 400 > /proc/sys/dev/raid/speed_limit_max
echo 100 > /proc/sys/dev/raid/speed_limit_min
echo %s > $S/sync_action; sleep 2
''' % what)
        a.notes.append('%s at %s' % (what, linux.progress(what)))
        if rnd.random() < 0.5:
            a.cut(linux)
        else:
            linux.stop()
        bsd.start(a)
        bsd.verify(a)
        a.write(bsd)
        bsd.verify(a)
        bsd.stop()
    linux.start(a)
    linux.verify(a)


def back(a, i):
    """A member that was out comes back in Linux."""
    d = linux.disk(i)
    linux.sh('''
mdadm $M --remove %s >/dev/null 2>&1
mdadm $M --re-add %s 2>&1 || {
	mdadm --zero-superblock %s; mdadm $M --add %s 2>&1; }
i=0
until grep -q in_sync $S/dev-%s/state && [ $(cat $S/sync_action) = idle ]; do
	sleep 0.2; i=$((i + 1)); [ $i -lt 900 ] || { echo "not back"; exit 1; }
done
''' % (d, d, d, d, os.path.basename(d)))


def degraded(a, **kw):
    """Start an array that lacks a member in FreeBSD."""
    if a.level == '5':
        disks('count')
        bsd.start(a, **kw)
        bsd.verify(a)
        bsd.readonly(a)
        bsd.stop()
        if any(disks.nwrites()):
            raise Bad('bsd: wrote')
    bsd.start(a, degraded=True, **kw)
    bsd.verify(a)


def t_fail_bsd(a):
    """a member fails while FreeBSD writes, comes back in Linux"""
    i = rnd.randrange(a.n)
    bsd.start(a)
    a.write(bsd, 150, during=lambda: (time.sleep(1), disks('fail', i)))
    a.write(bsd, 20)
    bsd.verify(a)
    bsd.stop()
    disks('heal', i)
    # With all of them there: the old one has to be left out.
    linux.start(a)
    a.model.compare(linux.read(a), 'linux with the old member')
    back(a, i)
    linux.verify(a)
    bsd.start(a)
    bsd.verify(a)
    a.write(bsd)
    bsd.stop()
    linux.start(a)
    linux.verify(a)


def t_fail_bsd_cut(a):
    """a member fails while FreeBSD writes, then a power cut"""
    i = rnd.randrange(a.n)
    bsd.start(a)
    a.write(bsd, 150, during=lambda: (time.sleep(1), disks('fail', i)))
    a.cut(bsd)
    disks('heal', i)
    if a.level == '5':
        dirty_degraded(a, i)
    else:
        linux.start(a)
        a.model.compare(linux.read(a), 'linux with the old member')
    back(a, i)
    linux.verify(a)


def t_noflush_bsd(a):
    """a member cannot flush while FreeBSD writes, then a power cut

    What it was given is gone.  So it has to be failed before a flush is
    reported as done."""
    i = rnd.randrange(a.n) if a.level == '5' else 0
    bsd.start(a)

    def during():
        # The array must stay dirty: marking it as clean needs a flush, too.
        time.sleep(1.5)
        disks('noflush', i)
        time.sleep(1)
        disks('cut', rnd.randrange(1 << 30))
    a.write(bsd, 100000, ms=5, during=during, cut=True)
    bsd.stop()
    disks('on')
    disks('heal', i)
    if a.level == '5':
        dirty_degraded(a, i)
    else:
        linux.start(a)
        a.model.compare(linux.read(a), 'linux with the old member')
    back(a, i)
    linux.verify(a)


def t_lateflush_bsd(a):
    """the last copy cannot flush when the array is to be marked clean

    It can a moment later, but may have lost what was written: the next flush
    has to fail, and only that one."""
    bsd.start(a)
    a.write(bsd, 150, during=lambda: (time.sleep(1), [
        disks('fail', i) for i in range(1, a.n)]))
    # The last close makes it clean at once, so keep it open.
    pid = sh(bsd.name, '(exec 9<>%s; exec sleep 600) >/dev/null 2>&1 & '
             'echo $!' % bsd.dev)
    a.write(bsd, 20, flush=False)
    disks('noflush', 0)
    time.sleep(12)
    disks('heal', 0)
    sh(bsd.name, 'kill %s' % pid)
    cmd = '%s write %s 1 1 0' % (RW[bsd.name], bsd.dev)
    for want in True, False:
        out = sh(bsd.name, cmd)
        if ('flush' in out) != want:
            raise Bad('%s: %s' % (bsd.name, out))
    bsd.verify(a)
    bsd.stop()
    for i in range(1, a.n):
        disks('heal', i)
    linux.start(a)
    a.model.compare(linux.read(a), 'linux with the old member')
    for i in range(1, a.n):
        back(a, i)
    linux.verify(a)


def dirty_degraded(a, i):
    """Nobody may start it without being forced.  What member i had can be
    damaged, and nothing else.  Leaves it running in Linux."""
    disks('count')
    for kw in {}, {'without': (i,)}:
        try:
            bsd.start(a, expect=False, degraded=True, **kw)
        except Refused as e:
            if 'not in sync' not in str(e):
                raise
    if any(disks.nwrites()):
        raise Bad('bsd: wrote')
    try:
        linux.start(a)
    except Bad:
        linux.stop()
    else:
        raise Bad('linux: starts it')
    linux.start(a, force=True)
    n = a.model.compare(linux.read(a), 'linux with the old member',
                        lambda s: a.holder(s) == i)
    a.notes.append('%d sectors damaged' % n)
    linux.sh('%s fill $M 0' % RW['linux'])
    a.model = Model(len(a.model.may), 0)


def t_fail_resync_bsd(a):
    """a member fails in a resync of FreeBSD"""
    bsd.start(a)
    a.cut(bsd)
    # A bitmap leaves little to do; not so slow that a member is late.
    for k in range(a.n):
        disks('slowread', k, 10 if a.bitmap else 0)
    bsd.start(a)
    for k in range(a.n):
        disks('slowread', k, 100)
    i = rnd.randrange(a.n)

    def fail():
        time.sleep(0.3 if a.bitmap else 3)
        s = bsd.resyncing()
        if not s:
            raise Bad('bsd: no resync')
        disks('fail', i)
    a.write(bsd, 30, ms=100, during=fail, errors=True)
    for k in range(a.n):
        disks('heal', k)
    bsd.stop()
    dirty_degraded(a, i)
    back(a, i)
    linux.verify(a)


def t_fail_resync_linux(a):
    """a member fails in a resync of Linux, FreeBSD goes on if it may"""
    linux.start(a)
    a.cut(linux)
    linux.start(a, resync=False)
    a.write(linux, 5)
    time.sleep(2)
    a.notes.append('resync at ' + linux.progress('resync', a.bitmap))
    i = rnd.randrange(a.n)
    linux.sh('mdadm $M --fail %s 2>&1; sleep 1' % linux.disk(i))
    linux.stop()
    # Whatever Linux makes of the rest, all have to read the same.
    try:
        linux.start(a, readonly=True)
    except Bad:
        pass
    else:
        n = a.model.compare(linux.read(a), 'linux without it',
                            lambda s: a.level == '5' and a.holder(s) == i)
        a.notes.append('%d sectors of it differ' % n)
    linux.stop()
    try:
        bsd.start(a, degraded=True)
    except Bad as e:
        if 'not in sync' not in str(e):
            raise
        a.notes.append('refused')
        dirty_degraded(a, i)
    else:
        a.notes.append('started')
        bsd.verify(a)
        a.write(bsd)
        bsd.verify(a)
        bsd.stop()
        linux.start(a)
        a.model.compare(linux.read(a), 'linux with the old member')
    back(a, i)
    linux.verify(a)


def spoil(a):
    """After a power cut data of one member cannot be read, and the parity in
    another place.  Returns the first of the sectors of the array."""
    bsd.start(a)
    a.cut(bsd)
    size = len(a.model.may)
    while True:
        s = rnd.randrange(size // 4, size // 2) // 8 * 8
        t = rnd.randrange(size // 2, size * 3 // 4) // 8 * 8
        i, (row, _), (other, j) = a.holder(s), a.place(s), a.place(t)
        if i != j:
            break
    disks('badsect', i, a.offset(i) + row + rnd.randrange(8), 1)
    disks('badsect', j, a.offset(j) + other + rnd.randrange(8), 1)
    return s


def wait_lost(want, stopped=False):
    for _ in range(100):
        time.sleep(2)
        if bsd.lost() == (want, stopped):
            return
    raise Bad('%s: lost %s, not %s' % (bsd.name, bsd.lost(), (want, stopped)))


def wait_sync():
    for _ in range(100):
        time.sleep(2)
        if not bsd.resyncing():
            return
    raise Bad('%s: resync does not end: %s' % (bsd.name, bsd.states()))


def find_lost(a, s):
    """The resync goes round what is lost."""
    bsd.start(a)
    a.put(bsd, len(a.model.may) // 8 * 8 - 8)     # it begins with a write
    wait_lost(1)
    bsd.verify(a, (s,))


def beside(a, s):
    """The next data in the same row, at the same place in the chunk"""
    chunk = int(a.args[a.args.index('-c') + 1]) * 2
    width = chunk * (a.n - 1)
    return s // width * width + (s % width + chunk) % width


def t_lost_bsd(a):
    """data cannot be read in a resync of FreeBSD, then it is written"""
    s = spoil(a)
    find_lost(a, s)
    a.put(bsd, beside(a, s))
    bsd.verify(a, (s,))
    bsd.stop()
    linux.start(a, readonly=True)
    start = linux.sh('cat $S/resync_start')
    linux.stop()
    if start != str(a.place(s)[0]):
        raise Bad('linux: would resync from %s, not %d' % (
            start, a.place(s)[0]))
    find_lost(a, s)
    a.put(bsd, s)
    wait_sync()
    bsd.verify(a)
    bsd.stop()
    linux.clean(a)
    linux.start(a)
    linux.verify(a)


def t_lost_linux(a):
    """FreeBSD has found lost data, Linux goes on"""
    s = spoil(a)
    may = a.model.may[s:s + 8]
    find_lost(a, s)
    a.put(bsd, beside(a, s))
    bsd.stop()
    linux.start(a)
    linux.sh('idle')
    text = linux.read(a)
    a.model.compare(text, 'linux', lambda t: t // 8 * 8 == s)
    n = sum(x[0] not in y for x, y in zip(a.model.may[s:s + 8], may))
    a.notes.append('%d of 8 sectors differ' % n if n else 'right')
    linux.verify(a)
    bsd.start(a)
    bsd.verify(a)
    bsd.stop()


def t_lost_fail_bsd(a):
    """another member fails after data has been lost"""
    s = spoil(a)
    find_lost(a, s)
    i = a.holder(s)
    j = rnd.choice([x for x in range(a.n) if x != i])
    disks('fail', j)
    a.put(bsd, len(a.model.may) // 8 * 8 - 8)
    a.put(bsd, 0)
    time.sleep(2)
    lost = [t for t in range(s % 8, len(a.model.may), 8)
            if a.place(t)[0] == a.place(s)[0] and a.holder(t) in (i, j)] \
        if a.level == '5' else [s]
    bsd.verify(a, lost)
    a.put(bsd, s)
    bsd.verify(a, [t for t in lost if t != s])
    bsd.stop()
    for k in range(a.n):
        disks('heal', k)
    dirty_degraded(a, j)
    back(a, j)
    linux.verify(a)


def t_lost_much_bsd(a):
    """more is lost than can be remembered"""
    bsd.start(a)
    a.cut(bsd)
    i = rnd.randrange(a.n)
    disks('badsect', i, a.offset(i) + 1024, 1600)
    bsd.start(a)
    a.put(bsd, len(a.model.may) // 8 * 8 - 8)
    wait_lost(64, True)
    tag = next(tags)
    sh(bsd.name, '%s fill %s %d' % (RW[bsd.name], bsd.dev, tag))
    a.model = Model(len(a.model.may), tag << 32)
    wait_sync()
    bsd.verify(a)
    bsd.stop()
    linux.clean(a)
    linux.start(a)
    linux.verify(a)


def t_dirty_missing(a):
    """a member is missing after a power cut"""
    linux.start(a)
    a.cut(linux)
    i = rnd.randrange(a.n)
    disks('count')
    try:
        bsd.start(a, without=(i,), expect=False, degraded=True)
    except Refused as e:
        if 'not in sync' not in str(e):
            raise
        a.notes.append(str(e))
    if any(disks.nwrites()):
        raise Bad('bsd: wrote')
    bsd.start(a)
    bsd.verify(a)
    a.write(bsd)
    bsd.stop()
    linux.start(a)
    linux.verify(a)


def t_fail_linux(a):
    """a member fails in Linux, FreeBSD writes without it, it comes back"""
    i = rnd.randrange(a.n)
    linux.start(a)
    d = linux.disk(i)
    linux.sh('mdadm $M --fail %s 2>&1; sleep 0.5' % d)
    a.write(linux, 20)
    linux.stop()
    degraded(a)         # with the old one there
    a.write(bsd)
    bsd.verify(a)
    bsd.stop()
    linux.start(a)
    a.model.compare(linux.read(a), 'linux with the old member')
    back(a, i)
    linux.verify(a)
    bsd.start(a)
    bsd.verify(a)
    bsd.stop()


def t_away_bsd(a):
    """a disk is missing in FreeBSD only, and is there again in Linux"""
    i = rnd.randrange(a.n)
    degraded(a, without=(i,))
    a.write(bsd)
    bsd.verify(a)
    bsd.stop()
    linux.start(a)
    a.model.compare(linux.read(a), 'linux with the old member')
    back(a, i)
    linux.verify(a)


def t_ctl_fail(a):
    """a member is taken out with graid fail, before anything was written"""
    i = rnd.randrange(a.n)
    bsd.start(a)
    bsd.fail(a, i)
    a.write(bsd)
    bsd.verify(a)
    bsd.stop()
    linux.start(a)
    a.model.compare(linux.read(a), 'linux with the old member')
    back(a, i)
    linux.verify(a)


def t_nosb(a):
    """the superblocks cannot be written in FreeBSD: no write may succeed"""
    where = {'0.90': (65536,), '1.0': (8192,)}.get(a.meta, ())
    bsd.start(a)
    for i in range(a.n):
        disks('failsb', i, *where)
    if a.write(bsd, errors=True):
        raise Bad('bsd: wrote without marking the array as dirty')
    bsd.stop()
    for i in range(a.n):
        disks('heal', i)
    linux.start(a)
    linux.verify(a)
    # Now with the array dirty already: a member fails and nothing says so.
    bsd.start(a)

    def fail():
        time.sleep(1)
        for i in range(1, a.n):
            disks('failsb', i, *where)
        disks('fail', 0)
    n = a.write(bsd, 1000, ms=5, during=fail, errors=True)
    a.notes.append('ended after %d writes' % n)
    if n == 4000:
        raise Bad('bsd: goes on')
    bsd.stop()
    for i in range(a.n):
        disks('heal', i)
    linux.start(a)
    linux.verify(a)


def t_without(a):
    """FreeBSD reads with each one of the members missing"""
    for i in range(a.n):
        bsd.start(a, write=False, without=(i,))
        bsd.verify(a)
        bsd.stop()


def t_refuse_missing(a):
    """a member is missing: refused"""
    disks('count')
    try:
        bsd.start(a, without=(rnd.randrange(a.n),), expect=False)
    finally:
        if any(disks.nwrites()):
            raise Bad('bsd: wrote')


def t_ppl_missing(a):
    """partial parity log, a member is missing: read, if it is clean"""
    linux.start(a)
    a.write(linux)
    linux.stop()
    i = rnd.randrange(a.n)
    disks('count')
    bsd.start(a, degraded=True, without=(i,))
    bsd.verify(a)
    bsd.readonly(a)
    bsd.stop()
    if any(disks.nwrites()):
        raise Bad('bsd: wrote')
    linux.start(a)
    a.cut(linux)
    disks('count')
    try:
        bsd.start(a, expect=False, degraded=True, without=(i,))
    finally:
        if any(disks.nwrites()):
            raise Bad('bsd: wrote')


def t_reshape(a):
    """Linux is stopped in the middle of a reshape: refused"""
    linux.start(a)
    linux.sh('''mdadm $M --add %s 2>&1
echo 400 > /proc/sys/dev/raid/speed_limit_max
echo 100 > /proc/sys/dev/raid/speed_limit_min
mdadm --grow $M -n %d --backup-file=/root/backup 2>&1
sleep 2
''' % (linux.disk(a.n), a.n + 1))
    a.notes.append('stopped at ' + linux.progress('reshape'))
    linux.stop()
    disks('count')
    try:
        bsd.start(a, expect=False, ndisks=a.n + 1)
    finally:
        if any(disks.nwrites()):
            raise Bad('bsd: wrote')


def t_readonly(a):
    """what FreeBSD does not write: it reads, and changes nothing"""
    for cut in (False, True):
        linux.start(a)
        a.write(linux)
        if cut:
            a.cut(linux)
        else:
            linux.stop()
        disks('count')
        bsd.start(a)
        bsd.verify(a)
        bsd.readonly(a)
        bsd.stop()
        if any(disks.nwrites()):
            raise Bad('bsd: wrote')
        linux.start(a)
        linux.verify(a)


R1 = [('1', n, m, b) for m, n in (('1.2', 2), ('1.2', 3), ('1.0', 2),
                                  ('1.1', 2), ('0.90', 2))
      for b in (False, True)]
R5 = [('5', 3, '1.2', False, '-c 64 -p left-symmetric'),
      ('5', 4, '1.2', True, '-c 32 -p left-asymmetric'),
      ('5', 5, '1.0', False, '-c 4 -p right-symmetric'),
      ('5', 3, '1.1', True, '-c 128 -p right-asymmetric'),
      ('5', 4, '0.90', False, '-c 64 -p left-symmetric'),
      ('5', 3, '0.90', True, '-c 16 -p right-symmetric')]
PPL = ('5', 3, '1.2', False, '-c 64 --consistency-policy ppl')
STRIPE = [('0', 3, '1.2', False, '-c 64'), ('0', 2, '1.0', False, '-c 4'),
          ('linear', 3, '1.2'), ('linear', 2, '0.90')]
TESTS = [(k, t) for k in R1 + R5 for t in (
    t_nowrite, t_nowrite_dirty, t_clean, t_cut_linux, t_cut_bsd, t_cut_both,
    t_resync_linux, t_resync_bsd, t_resync_done, t_rebuild_linux,
    t_check_linux, t_fail_bsd, t_fail_bsd_cut, t_noflush_bsd,
    t_fail_linux, t_away_bsd, t_nosb,
    t_ctl_fail, t_without)] + \
    [(k, t_lateflush_bsd) for k in R1] + \
    [(k, t) for k in R5 for t in (
        t_fail_resync_bsd, t_fail_resync_linux, t_dirty_missing, t_lost_bsd,
        t_lost_linux, t_lost_fail_bsd, t_lost_much_bsd)] + \
    [(k, t) for k in STRIPE for t in (
        t_nowrite, t_clean, t_cut_linux, t_cut_bsd, t_refuse_missing)] + \
    [(PPL, t) for t in (t_nowrite, t_readonly, t_ppl_missing)] + \
    [(R5[0], t_reshape), (('5', 3, '1.2', True, '-c 64'), t_reshape)]


if bsd.name == 'netbsd':        # has no command for it
    TESTS = [x for x in TESTS if x[1] is not t_ctl_fail]


def main():
    count = {}
    # An array left from a run that was cut short, or that a guest found when
    # it got the disks, would write its old superblocks over the new ones.
    bsd.stop()
    linux.stop()
    for r in range(nround):
        for kind, test in TESTS:
            tag = '%s/%d/%s%s%s/%s' % (
                kind[0], kind[1], kind[2],
                '/bitmap' if len(kind) > 3 and kind[3] else '',
                '/' + '-'.join(kind[4].split()[1::2]) if len(kind) > 4 and
                kind[0] == '5' else '', test.__name__[2:])
            if not re.search(only, tag):
                continue
            log('====', tag)
            why = ''
            try:
                a = None
                a = Array(*kind)
                test(a)
                res = 'passed'
            except Refused as e:
                res, why = 'refused', str(e)
            except (Bad, subprocess.TimeoutExpired) as e:
                res, why = 'BAD', str(e)
            count[res] = count.get(res, 0) + 1
            why = '; '.join((a.notes if a else []) + [why] * bool(why))
            print('%-8s %-44s %s' % (res, tag, why), flush=True)
            log('====', res, why)
            disks('on')
            for i in range(NDISKS):
                disks('heal', i)
            if bsd.timeouts() != 0:
                sys.exit('bsd: SCSI timeouts, results are not valid')
            bsd.stop()
            linux.stop()
    print(count)
    return 'BAD' in count


sys.exit(main())
