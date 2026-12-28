#!/usr/bin/env python3
"""run.py <kernel> <command file> <log>: run the commands in a VM, the whole console goes to the log.

A line "#BOOT" in the command file starts the next boot with the same disk, "#HOST ..." runs a command here in between,
and "KILLME" on the console cuts the power, FAILON and FAILOFF make and remove the file nbd.fail. A kernel that stops in ddb, or says nothing for QUIET seconds, is asked for
its backtraces. That ends the test, unless GOON is set.
"""
import os
import re
import socket
import subprocess
import sys
import time

krn, cmd, log = sys.argv[1:4]
env = os.environ
quiet = int(env.get('QUIET', '120'))
out = open(log, 'wb')
buf = b''
last = time.time()


def boot(text, n):
    global buf, last
    with open('c.img', 'wb') as f:
        f.write((open('ffs-one/fn').read() + open('vars').read() + text + '\n').encode().ljust(65536, b'\0'))
    for s in ('con', 'mon'):
        if os.path.exists(s):
            os.unlink(s)
    a = ['qemu-system-x86_64', '-M', 'q35', '-accel', 'kvm', '-cpu', 'host', '-smp', env.get('SMP', '4'), '-m', '3072',
         '-kernel', krn, '-append', 'console=com root=ld0d rw', '-display', 'none', '-no-reboot',
         '-chardev', 'socket,id=s0,path=con,server=on,wait=on', '-serial', 'chardev:s0',
         '-monitor', 'unix:mon,server=on,wait=off']
    disc = 'driver=qcow2,discard=unmap,file.driver=file,file.filename=e.img'
    if env.get('BLKDEBUG'):
        # on top of qcow2, which does not pass on the errors of the discards that it does itself
        disc = ('driver=blkdebug,config=ffs-one/t/%s,discard=unmap,image.driver=qcow2,image.discard=unmap,image.file.driver=file,'
                'image.file.filename=e.img' % env['BLKDEBUG'])
    for i, d in enumerate(('format=raw,file=root.raw,snapshot=on', 'format=raw,file=c.img',
                           'format=raw,file=%s,throttling.iops-total=%s' % (
                               'nbd+unix:///?socket=nbd.s' if os.path.exists('nbd.s') else 'd.img', env.get('IOPS', '1000000')), disc)):
        a += ['-drive', f'if=none,id=k{i},{d}', '-device', f'virtio-blk-pci,drive=k{i}']
    if env.get('BLKDEBUG'):
        a += ['-trace', 'virtio_blk_req_complete', '-D', 'q.log']
    q = subprocess.Popen(a, stdin=subprocess.DEVNULL)
    s = socket.socket(socket.AF_UNIX)
    for _ in range(100):
        try:
            s.connect('con')
            break
        except OSError:
            time.sleep(.2)
    else:
        sys.exit('qemu did not start')
    s.settimeout(1)
    out.write(b'=== boot %d ===\n' % n)
    buf, last = b'', time.time()

    def rd():
        global buf, last
        try:
            d = s.recv(65536)
        except socket.timeout:
            return True
        except OSError:
            return False
        if not d:
            return False
        out.write(d.replace(b'\r', b''))
        out.flush()
        buf, last = (buf + d)[-4000:], time.time()
        return True

    def ask(line):
        global buf
        buf = b''
        s.sendall(line.encode() + b'\r')
        t = time.time()
        while time.time() - t < 20 and rd():
            if re.search(rb'db\{\d+\}> $', buf):
                return

    how = 'ended'
    while rd():
        if buf.rfind(b'FAILON') > buf.rfind(b'FAILOFF'):
            open('nbd.fail', 'w').close()
        elif os.path.exists('nbd.fail'):
            os.unlink('nbd.fail')
        if b'KILLME' in buf:
            how = 'power cut'
            break
        if re.search(rb'db\{\d+\}> $', buf):
            how = 'stopped in ddb'
            break
        if time.time() - last > quiet:
            how = 'silent for %d s' % quiet
            out.write(b'\n=== silent, break ===\n')
            m = socket.socket(socket.AF_UNIX)
            m.connect('mon')
            m.sendall(b'chardev-send-break s0\n')
            t = time.time()
            while time.time() - t < 20 and rd() and not re.search(rb'db\{\d+\}> $', buf):
                pass
            break
    if how[0] == 's':
        ask('bt')
        ask('ps')
        ps = open(log, 'rb').read().decode(errors='replace')
        for p in list(dict.fromkeys(re.findall(r'^([1-9]\d*) +\d+ +\d .*ffff\w+ +\S+ (?!kqueue)\S+\s*$', ps, re.M)))[-12:]:
            ask(f'bt/t 0t{p}')
    q.kill()
    q.wait()
    if env.get('BLKDEBUG'):
        # the status of the requests as the device returned it: 0 is OK, 1 is VIRTIO_BLK_S_IOERR
        st = re.findall(r'virtio_blk_req_complete .*?(vdev \S+) .*status (\d+)', open('q.log', errors='replace').read())
        for d in sorted(set(st)):
            out.write(b'\n=== host: %s returned status %s %d times ===' % (d[0].encode(), d[1].encode(), st.count(d)))
    out.write(b'\n=== boot %d: %s ===\n' % (n, how.encode()))
    return how


res, n = [], 0
for part in re.split(r'(?m)^(?=#BOOT|#HOST)', open(cmd).read()):
    if part.startswith('#HOST'):
        do = part.split('\n')[0][6:]
        r = subprocess.run(do, shell=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out.write(b'=== host: ' + do.encode() + b' ===\n' + r.stdout)
        continue
    if not re.sub(r'(?m)^#.*', '', part).strip():
        continue
    n += 1
    res.append(boot(part, n))
    if res[-1][0] == 's' and not env.get('GOON'):
        break
print(', '.join('%d %s' % (res.count(r), r) for r in dict.fromkeys(res)))
