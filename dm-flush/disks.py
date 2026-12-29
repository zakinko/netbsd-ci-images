#!/usr/bin/env python3
"""Disks that can lose power.

    disks.py socket control number megabytes

An NBD server for qemu, exports "0", "1", ...  A write is only in the cache of
the disk until a flush or FUA.  Through the other socket, one command a line:

    cut SEED    power goes: of what is in the caches a random part gets to the
                disk, even parts of single writes, and nothing works any more
    on          power comes back
    fail N [r]  disk N fails writes, with r reads too
    failsb N [BYTES]
                disk N fails writes to the first megabyte, or to the last BYTES
    badsect N SECTOR COUNT [stuck]
                reads of these sectors fail until they are written, or always
    noflush N   disk N fails flushes only
    slow N MS, slowread N MS
                writes to disk N, or reads, take longer
    heal N      ends all of these
    count       how many writes and flushes each disk has had; starts over
    zero        all disks empty
    save FILE, load FILE
"""

import os, pickle, random, socket, struct, sys, threading, time

# For this one the guests do not try again and again, as they do for EIO.
ENOSPC = 28
lock = threading.RLock()


def sectors(off, n):
    return range(off // 512, (off + n + 511) // 512)


class Disk:
    def __init__(self, size):
        self.size = size
        self.clear()

    def clear(self):
        self.disk = bytearray(self.size)    # after a power cut
        self.now = bytearray(self.size)     # what a read returns
        self.cache = []
        self.badread = self.badwrite = self.badflush = False
        self.badsb = None
        self.badsect, self.stuck = set(), False
        self.delay = [0, 0]                 # read, write
        self.nwrite = self.nflush = 0

    def write(self, off, data, fua):
        self.now[off:off + len(data)] = data
        self.nwrite += 1
        if self.badsect and not self.stuck:
            self.badsect.difference_update(sectors(off, len(data)))
        if fua:
            # what was written there before does not come out later
            self.disk[off:off + len(data)] = data
            end = off + len(data)
            self.cache = [w for w in self.cache
                          if w[0] >= end or w[0] + len(w[1]) <= off] + \
                [x for w in self.cache if w[0] < end and w[0] + len(w[1]) > off
                 for x in ((w[0], w[1][:max(0, off - w[0])]),
                           (max(end, w[0]), w[1][max(0, end - w[0]):]))
                 if x[1]]
        else:
            self.cache.append((off, data))

    def flush(self):
        for off, data in self.cache:
            self.disk[off:off + len(data)] = data
        self.cache = []
        self.nflush += 1

    def cut(self, rnd):
        for off, data in self.cache:
            p = rnd.choice((0, 0, 0.5, 1, 1))
            for i in range(0, len(data), 512):
                if rnd.random() < p:
                    self.disk[off + i:off + i + 512] = data[i:i + 512]
        self.cache = []
        self.now[:] = self.disk


def recvall(s, n):
    b = bytearray()
    while len(b) < n:
        x = s.recv(n - len(b))
        if not x:
            raise EOFError
        b += x
    return bytes(b)


def serve(s, disks, power):
    try:
        s.sendall(b'NBDMAGICIHAVEOPT' + struct.pack('>H', 3))
        recvall(s, 4)
        while True:
            _, opt, n = struct.unpack('>8sII', recvall(s, 16))
            data = recvall(s, n)

            def reply(t, d=b''):
                s.sendall(struct.pack('>QIII', 0x3e889045565a9, opt, t,
                                      len(d)) + d)
            flags = 1 | 4 | 8           # flush and FUA
            if opt == 7:                # GO
                k = struct.unpack('>I', data[:4])[0]
                d = disks[int(data[4:4 + k])]
                reply(3, struct.pack('>HQH', 0, d.size, flags))
                reply(1)
                break
            elif opt == 2:              # ABORT
                reply(1)
                return
            else:
                reply(0x80000001)
        while True:
            _, fl, cmd, cookie, off, n = struct.unpack('>IHHQQI',
                                                       recvall(s, 28))
            data = recvall(s, n) if cmd == 1 else b''
            out, error = b'', 0
            with lock:
                if cmd == 2:
                    return
                if not power[0] or (cmd == 0 and d.badread) or \
                        (cmd == 0 and d.badsect and
                         not d.badsect.isdisjoint(sectors(off, n))) or \
                        (cmd != 0 and d.badwrite) or \
                        (cmd == 1 and d.badsb and off in d.badsb) or \
                        (cmd == 3 and d.badflush):
                    error = ENOSPC
                elif cmd == 0:
                    out = bytes(d.now[off:off + n])
                elif cmd == 1:
                    d.write(off, data, fl & 1)
                elif cmd == 3:
                    d.flush()
                else:
                    error = 22
                delay = d.delay[cmd] if cmd < 2 else 0
            if delay:
                time.sleep(delay)
                if not power[0]:
                    error = ENOSPC
            if error:
                out = b''       # an error reply has no data after it
            s.sendall(struct.pack('>IIQ', 0x67446698, error, cookie) + out)
    except (EOFError, OSError):
        pass
    finally:
        s.close()


def command(a, disks, power):
    if a[0] == 'cut':
        power[0] = False
        rnd = random.Random(int(a[1]))
        for d in disks:
            d.cut(rnd)
    elif a[0] == 'on':
        power[0] = True
    elif a[0] == 'fail':
        disks[int(a[1])].badwrite = True
        disks[int(a[1])].badread = len(a) > 2
    elif a[0] == 'heal':
        d = disks[int(a[1])]
        d.badwrite = d.badread = d.badflush = False
        d.badsb = None
        d.badsect = set()
        d.delay = [0, 0]
    elif a[0] == 'failsb':
        d = disks[int(a[1])]
        n = len(d.now)
        d.badsb = range(n - int(a[2]), n) if len(a) > 2 else range(1 << 20)
    elif a[0] == 'badsect':
        d = disks[int(a[1])]
        d.badsect = set(range(int(a[2]), int(a[2]) + int(a[3])))
        d.stuck = len(a) > 4
    elif a[0] == 'noflush':
        disks[int(a[1])].badflush = True
    elif a[0] in ('slowread', 'slow'):
        disks[int(a[1])].delay[a[0] == 'slow'] = int(a[2]) / 1000
    elif a[0] == 'count':
        r = ' '.join('%d/%d' % (d.nwrite, d.nflush) for d in disks)
        for d in disks:
            d.nwrite = d.nflush = 0
        return r
    elif a[0] == 'zero':
        for d in disks:
            d.clear()
    elif a[0] == 'save':
        with open(a[1], 'wb') as f:
            pickle.dump([bytes(d.now) for d in disks], f)
    elif a[0] == 'load':
        with open(a[1], 'rb') as f:
            for d, b in zip(disks, pickle.load(f)):
                d.clear()
                d.disk[:] = d.now[:] = b
    else:
        return 'what?'
    return 'ok'


def control(path, disks, power):
    l = socket.socket(socket.AF_UNIX)
    l.bind(path)
    l.listen(4)
    while True:
        s, _ = l.accept()
        try:
            with s, s.makefile('rw') as f:
                for line in f:
                    with lock:
                        r = command(line.split(), disks, power)
                    f.write(r + '\n')
                    f.flush()
        except OSError:
            pass    # gone without waiting for the answer


def main():
    path, ctl, n, mb = sys.argv[1:]
    for p in (path, ctl):
        if os.path.exists(p):
            os.unlink(p)
    disks = [Disk(int(mb) << 20) for _ in range(int(n))]
    power = [True]
    threading.Thread(target=control, args=(ctl, disks, power),
                     daemon=True).start()
    l = socket.socket(socket.AF_UNIX)
    l.bind(path)
    l.listen(32)
    while True:
        s, _ = l.accept()
        threading.Thread(target=serve, args=(s, disks, power),
                         daemon=True).start()


main()
