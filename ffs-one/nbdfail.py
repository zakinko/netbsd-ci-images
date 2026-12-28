# nbdfail.py <image> <socket> <from> <to> <file> <n>: NBD server that fails the writes in the byte range while the file is there,
# but not the first n of them
import os, socket, struct, sys, threading
img, path, lo, hi, flag, skip = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), sys.argv[5], int(sys.argv[6])
fd = os.open(img, os.O_RDWR); size = os.fstat(fd).st_size
s = socket.socket(socket.AF_UNIX); s.bind(path); s.listen(1); c, _ = s.accept(); lock = threading.Lock()
def get(n):
    b = b''
    while len(b) < n:
        x = c.recv(n - len(b))
        if not x: raise EOFError
        b += x
    return b
def answer(cookie, data=b'', error=0):
    with lock:
        try: c.sendall(struct.pack('>IIQ', 0x67446698, error, cookie) + data)
        except OSError: pass
c.sendall(b'NBDMAGICIHAVEOPT' + struct.pack('>H', 1)); get(4)
while True:
    _, opt, n = struct.unpack('>8sII', get(16)); get(n)
    rep = lambda t, d=b'': c.sendall(struct.pack('>QIII', 0x3e889045565a9, opt, t, len(d)) + d)
    if opt in (6, 7):		# INFO, GO
        rep(3, struct.pack('>HQH', 0, size, 1 | 4)); rep(1)	# HAS_FLAGS | SEND_FLUSH
        if opt == 7: break
    else: rep(0x80000001)
seen = 0
try:
    while True:
        _, _, t, cookie, off, n = struct.unpack('>IHHQQI', get(28))
        if t == 0: answer(cookie, os.pread(fd, n, off))
        elif t == 1:
            d = get(n)
            bad = False
            if off < hi and off + n > lo:
                seen = seen + 1 if os.path.exists(flag) else 0
                bad = seen > skip
                if seen and not bad: print('good', off, n, flush=True)
            if bad: print('FAILED', off, n, flush=True); answer(cookie, error=5)
            else: os.pwrite(fd, d, off); answer(cookie)
        elif t == 2: break
        else: answer(cookie)
except (EOFError, ConnectionError): pass
print('client gone', flush=True)
