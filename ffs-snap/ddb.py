#!/usr/bin/env python3
# ddb.py KERNEL DISK SECS PROC: 起動して SECS 秒後に ddb に入り、名前が PROC の process の backtrace を二度取る。
import re, socket, subprocess, sys, time

kern, disk, secs, name = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
q = subprocess.Popen(['qemu-system-x86_64', '-M', 'q35', '-enable-kvm', '-cpu', 'host', '-smp', '4', '-m', '1024',
    '-kernel', kern, '-append', 'console=com root=ld0d rw',
    '-drive', 'if=none,id=k0,format=raw,file=root.raw,snapshot=on', '-device', 'virtio-blk-pci,drive=k0',
    '-drive', 'if=none,id=k1,format=raw,file=cmd', '-device', 'virtio-blk-pci,drive=k1',
    '-drive', f'if=none,id=k2,format=raw,file={disk}', '-device', 'virtio-blk-pci,drive=k2', '-display', 'none',
    '-chardev', 'socket,id=s0,path=ser,server=on,wait=on', '-serial', 'chardev:s0',
    '-monitor', 'unix:mon,server=on,wait=off', '-no-reboot'], stderr=subprocess.DEVNULL)

def dial(p):
    for _ in range(100):
        try:
            s = socket.socket(socket.AF_UNIX); s.connect(p); s.settimeout(1); return s
        except OSError:
            time.sleep(0.1)
    sys.exit('no socket ' + p)

ser, log = dial('ser'), b''
mon = dial('mon')

def pull(sec, until=None):
    global log
    got, end = b'', time.time() + sec
    while time.time() < end and not (until and until in got):
        try:
            b = ser.recv(65536)
        except socket.timeout:
            continue
        except OSError:
            break
        if not b:
            break
        got += b
        if b'--db_more--' in got[-40:]:
            ser.sendall(b' ')
    log += got
    return got.decode('latin-1').replace('\r', '')

def cmd(c, sec=20):
    ser.sendall(c.encode() + b'\r')
    return pull(sec, b'db{')

out = pull(secs, b'T END')
print('\n'.join(l for l in out.splitlines() if l.startswith('T ')))
print('console lines "file system full":', out.count('file system full'))
if 'T END' in out:
    print('finished by itself')
elif q.poll() is not None:
    print('ended by itself, no T END (panic?)')
else:
    for turn in 1, 2:
        mon.sendall(b'chardev-send-break s0\n')
        x = pull(15, b'db{')
        print('ddb:', 'db{' in x)
        ps = cmd('ps')
        pids = [l.split()[0].lstrip('>') for l in ps.splitlines() if re.search(r'\b' + name + r'\b', l) and l.split()[0].lstrip('>').isdigit()]
        for l in ps.splitlines():
            if re.search(r'\b(' + name + r'|ioflush|pgdaemon|sh)\b', l):
                print('  ps', l)
        for p in dict.fromkeys(pids):
            print(f'backtrace {turn} of {p}')
            print('\n'.join(cmd(f'bt/t 0t{p}').splitlines()))
        ser.sendall(b'c\r')
        pull(5)
q.kill(); q.wait()
open('l', 'wb').write(log)
