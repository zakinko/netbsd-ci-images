#!/usr/bin/env python3
"""run.py <arch> <kernel>:<scene>:<count>...: boot guests and count how they end.

halt3, halt24: n virtio disks, a small write to each, then halt -p.  hot24: the same with halt -qp.
flush: a disk without indirect descriptors under load, and DIOCCACHESYNC.  flushi: with them.
hoto24: like hot24, the queue interrupts on cpu 1 and halt on cpu 0.
dump: reboot -d on an idle dump disk, then savecore in a second boot.  dumpl: under load.  dumpn: load, no indirect descriptors.
dumpq: load, a queue of 8.  dumpo: idle, the interrupt on cpu 1 and reboot on cpu 0.  hd: halt -d with a sync, for ports that dump first.
lat.P.C.I[.i]: P readers, C CPUs, I requests/s at most (0: no limit): the time of a DIOCCACHESYNC; without indirect descriptors unless i.
mix.P.C.I.S.opts: P processes that read and write next to S that sync.  i: indirect, q: a queue of 8, e: every flush fails,
d: drvctl -d meanwhile, s: drvctl -S and -R meanwhile.  hotl[iqs1]: halt -qp, which flushes by polling, with 300 (s: 40) processes at work and 4 that flush; 1: one CPU.
A fourth field is the number of guests at a time."""
import concurrent.futures as cf, collections, os, re, socket, subprocess, sys, time
arch = sys.argv[1]
os.makedirs('log', exist_ok=True)
for a in sys.argv[2:]:
    if not os.path.exists('out/%s/netbsd' % a.split(':')[0]): sys.exit('no kernel ' + a)
Q = {'amd64': ['qemu-system-x86_64', '-M', 'q35', '-accel', 'kvm', '-cpu', 'host'], 'i386': ['qemu-system-i386', '-M', 'q35', '-accel', 'kvm', '-cpu', 'host'],
     'virt68k': ['qemu-system-m68k', '-M', 'virt', '-cpu', 'm68040']}[arch]
X86 = arch != 'virt68k'
if os.environ.get('TCG'): Q[4:7] = ['tcg,thread=multi', '-cpu', 'max']   # slower, so the two CPUs meet more often
MOVE = 'for i in $(jot %d 0); do intrctl affinity -i "msix$i vec 1" -c 1; done; intrctl list; '
SWAP = 'dkctl ld2 addwedge sw 64 900000 swap; swapctl -D /dev/dk0; '
CMD = {'halt': 'sync; halt -p; sleep 1000', 'hot': 'halt -qp; sleep 1000',
       'flush': 'lt load /dev/rld2d 140 & sleep 3; lt sync /dev/rld2d 200; halt -qnp; sleep 1000',
       'dump': SWAP + 'sleep 1; reboot -qnd; sleep 1000',
       'save': SWAP + 'dd if=/dev/rld3d of=netbsd bs=64k 2>/dev/null; savecore -v -N /mnt/netbsd /mnt 2>&1 | sed "s/^/R /"; ls -l | sed "s/^/R /"; halt -qnp; sleep 1000'}
CMD['hd'] = SWAP + 'halt -qd; sleep 1000'
CMD['dumpo'] = SWAP + MOVE % 4 + 'sleep 1; schedctl -A 0 reboot -qnd; sleep 1000'
CMD['dumpl'] = SWAP + 'ulimit -p 1000; lt load /dev/rld2d 270 & sleep 2; lt sync /dev/rld2d 1000000 & sleep 3; reboot -qnd; sleep 1000'
if not X86: CMD = {k: re.sub(r'(rld\w)d', r'\1c', v) for k, v in CMD.items()}
WR = 'for i in $(jot %d 4); do dd if=/dev/zero of=/dev/rld${i}d bs=64k count=4 2>/dev/null & done; wait; '
if not X86: WR = WR.replace('}d', '}c')

def boot(krn, cmd, log, extra=0, opt='', drv2='', d2=None, smp='2', quiet=90, onpanic=1, pic='', flushfail=False):
    t = log.replace('log/', 'tmp-').replace('/', '-'); os.makedirs(t, exist_ok=True)
    def img(n, size, data=b''):
        with open(f'{t}/{n}', 'wb') as f: f.write(data); f.truncate(size)
        return f'{t}/{n}'
    a = Q + ['-smp', smp if X86 else '1', '-m', '256', '-display', 'none', '-no-reboot', '-kernel', f'out/{krn}/netbsd', '-append', 'root=ld0d console=com rw' if X86 else 'root=ld0c']
    if X86: a.append('-nodefaults')
    if pic: a[4:7] = ['tcg,thread=multi', '-cpu', 'max']   # QEMU 8.2 with KVM fails an assertion when a guest moves an MSI-X vector
    disks = [('root.raw', ',snapshot=on', ''), (img('c', 65536, (f'sysctl -qw ddb.onpanic={onpanic}\n' + cmd + '\n').encode()), '', ''),
             (d2 or img('d', 512 << 20), drv2, opt), (f'out/{krn}/netbsd', ',readonly=on', '')] + [(img(f'x{i}', 8 << 20), '', '') for i in range(extra)]
    for i, (f, d, o) in enumerate(disks):
        src = f'if=none,id=k{i},format=raw,file={f}{d}'
        if flushfail and i == 2: src = (f'if=none,id=k{i},driver=raw,file.driver=blkdebug,file.image.driver=file,file.image.filename={f},'
            f'file.inject-error.0.event=none,file.inject-error.0.iotype=flush,file.inject-error.0.errno=5{d}')
        a += ['-drive', src, '-device', (f'virtio-blk-pci,addr={i + 3:#x},' if X86 else f'virtio-blk-device,bus=virtio-mmio-bus.{i},') + f'drive=k{i}{o}']
    a += ['-chardev', f'socket,id=s0,path={t}/con,server=on,wait=on', '-serial', 'chardev:s0', '-monitor', 'none']
    out = open(log, 'ab'); q = subprocess.Popen(a, stdin=subprocess.DEVNULL, stderr=out); s = socket.socket(socket.AF_UNIX)
    for _ in range(100):
        try: s.connect(f'{t}/con'); break
        except OSError: time.sleep(.1)
    s.settimeout(1); buf, last, how = b'', time.time(), 'ended'
    while True:
        try: d = s.recv(65536)
        except socket.timeout: d = None
        except OSError: break
        if d == b'': break
        if d: out.write(d.replace(b'\r', b'')); out.flush(); buf = (buf + d)[-4000:]; last = time.time()
        if re.search(rb'db(\{\d+\})?> $', buf):
            how = 'ddb'
            for c in (b'bt\r', b'show registers\r') + ((b'mach cpu 1\r', b'bt\r', b'ps\r') if X86 else ()):
                s.sendall(c); e = time.time() + 5; b2 = b''
                while time.time() < e and not re.search(rb'db(\{\d+\})?> $', b2):
                    try: b2 += s.recv(65536)
                    except socket.timeout: pass
                    except OSError: break
                out.write(b2.replace(b'\r', b''))
            break
        if time.time() - last > quiet: how = 'silent'; break
    q.kill(); q.wait(); out.write(f'\n=== {how}\n'.encode()); out.close()
    if d2 is None: subprocess.run(['rm', '-rf', t])
    return how

def why(log):
    x = open(log, 'rb').read().decode(errors='replace')
    r = [re.sub(r'R -rw.* (\d+) \w+ +\d+ +[\d:]+ ', r'R \1 ', l) for l in x.split('\n') if re.match(r'R (sync|lat|mix|drvctl|savecore: (no core|reboot|panic)|-rw.*core$)', l)]
    m = re.search(r'panic: (.*)|fatal (.*) in .* mode|(uvm_fault.*)|(assertion.*)', x)
    b = re.findall(r'^(\w+)\(.*\) at (netbsd:\S+)', x, re.M)
    if m: r.append(re.sub(r'0x[0-9a-f]+', 'X', m.group(0))[:110])
    if 'Assertion `' in x: r.append('QEMU assertion')
    if '\nR kernel' not in x: r.append('NOT BOOTED')
    if b: r.append(' < '.join(y for _, y in b if not re.search(r'trap|breakpoint|panic', y))[:150])
    d = re.findall(r'(succeeded|aborted from console|i/o error|device bad|^error \d+|error 35)', x, re.M)
    if d: r.append('dump ' + d[0])
    return ' | '.join(r)

def one(k, scene, n):
    log = f'log/{k}-{scene}-{n}'
    if scene[:4] == 'halt': how = boot(k, WR % int(scene[4:]) + CMD['halt'], log, int(scene[4:]))
    elif scene[:4] == 'hoto': how = boot(k, WR % int(scene[4:]) + MOVE % (int(scene[4:]) + 4) + 'schedctl -A 0 ' + CMD['hot'], log, int(scene[4:]), pic='tcg')
    elif scene[:4] == 'hotl':
        how = boot(k, 'sysctl -qw kern.maxproc=2000; ulimit -p 1000; ' + ('lt mix /dev/rld2d 40 4 1000' if 's' in scene[4:] else 'lt mix /dev/rld2d 300 4 1000') + ' & sleep 8; echo "R sync halt now"; halt -qp; sleep 1000', log,
                   opt=('' if 'i' in scene[4:] else ',indirect_desc=off') + (',queue-size=8' if 'q' in scene[4:] else ''), drv2=',throttling.iops-total=2000', smp='1' if '1' in scene[4:] else '2')
    elif scene[:3] == 'mix':
        p, c, io, ns, o = (scene + '.').split('.')[1:6]; opt = (',queue-size=8' if 'q' in o else ',queue-size=256') + ('' if 'i' in o else ',indirect_desc=off')
        bg = ''
        if 'd' in o: bg = '(sleep 5; n=0; for i in $(jot 200); do drvctl -d ld2 2>/dev/null && n=$((n + 1)); done; echo "R drvctl -d: $n of 200 went through") & '
        if 's' in o: bg = '(sleep 5; n=0; for i in $(jot 20); do drvctl -S ld2 && drvctl -R ld2 && n=$((n + 1)); sleep .5; done; echo "R drvctl -S and -R: $n of 20 went through") & '
        end = 'drvctl -d ld2 && echo "R drvctl -d at the end: gone"; ' if 'd' in o else ''
        how = boot(k, f'sysctl -qw kern.maxproc=2000; ulimit -p 1000; {bg}lt mix /dev/rld2d {p} {ns} 40; {end}halt -qp; sleep 1000', log, opt=opt,
                   drv2=(f',throttling.iops-total={io}' if io != '0' else ''), smp=c, quiet=150, flushfail='e' in o)
    elif scene[:3] == 'lat':
        p, c, io = scene.split('.')[1:4]; opt = ',queue-size=256' + ('' if scene[-1] == 'i' else ',indirect_desc=off')
        how = boot(k, f'sysctl -qw kern.maxproc=2000; ulimit -p 1000; (sleep 20; iostat -x -c 3 -w 5 ld2 | sed "s/^/I /") & lt lat /dev/rld2d {p} 60; halt -qnp; sleep 1000', log, opt=opt, drv2=f',throttling.iops-total={io}' if io != '0' else '', smp=c, quiet=200)
    elif scene[:3] == 'hot': how = boot(k, WR % int(scene[3:]) + CMD['hot'], log, int(scene[3:]))
    elif scene[:5] == 'flush': how = boot(k, CMD['flush'], log, opt='' if scene[5:] == 'i' else ',indirect_desc=off', drv2=',throttling.iops-total=2000')
    else:
        d2 = f'd2-{k}-{scene}-{n}'; subprocess.run(['truncate', '-s', '512m', d2], check=True)
        load = scene[4:].replace('o', ''); o = {'n': ',indirect_desc=off', 'q': ',queue-size=8'}.get(load, '')
        how = boot(k, CMD[scene if scene in CMD else 'dumpl'], log, opt=o, drv2=',throttling.iops-total=300' if load else '', d2=d2, pic='tcg' if scene == 'dumpo' else '')
        how += '+' + boot(k, CMD['save'], log, d2=d2); subprocess.run(['rm', '-f', d2])
    return scene, how, why(log), log

rc = 0
for a in sys.argv[2:]:
    k, scene, cnt, par = (a + ':2').split(':')[:4]; c = collections.Counter(); first = {}; t0 = time.time()
    with cf.ThreadPoolExecutor(int(par)) as ex:
        for _, how, w, log in ex.map(lambda i: one(k, scene, i), range(int(cnt))): c[(how, w)] += 1; first.setdefault((how, w), log)
    print(f'######## {k} {scene}, {cnt} guests, {par} at a time, {time.time() - t0:.0f} s')
    for (how, w), n in c.most_common(12): print(f'{n:4d} {how}: {w}   [{first[(how, w)]}]')
    sys.stdout.flush()
