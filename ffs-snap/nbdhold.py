# nbdhold.py <image> <socket> <from> <to> <seconds>: NBD server that keeps every write in the byte range waiting,
# like a disk that needs long for one sector.  Other requests are answered at once.  A write that is still
# waiting when the client goes away is lost.
import os, socket, struct, sys, threading, time
img, path, lo, hi, secs = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), float(sys.argv[5])
fd = os.open(img, os.O_RDWR); size = os.fstat(fd).st_size
s = socket.socket(socket.AF_UNIX); s.bind(path); s.listen(1); c, _ = s.accept(); lock = threading.Lock(); gone = False
def get(n):
    b = b''
    while len(b) < n:
        x = c.recv(n - len(b))
        if not x: raise EOFError
        b += x
    return b
def answer(cookie, data=b''):
    with lock:
        try: c.sendall(struct.pack('>IIQ', 0x67446698, 0, cookie) + data)
        except OSError: pass
c.sendall(b'NBDMAGICIHAVEOPT' + struct.pack('>H', 1)); get(4)
while True:
    _, opt, n = struct.unpack('>8sII', get(16)); get(n)
    rep = lambda t, d=b'': c.sendall(struct.pack('>QIII', 0x3e889045565a9, opt, t, len(d)) + d)
    if opt in (6, 7):		# INFO, GO
        rep(3, struct.pack('>HQH', 0, size, 1 | 4)); rep(1)	# HAS_FLAGS | SEND_FLUSH
        if opt == 7: break
    else: rep(0x80000001)
def held(cookie, off, data):
    print('HELD', off, len(data), flush=True); time.sleep(secs)
    if not gone: os.pwrite(fd, data, off); print('WRITTEN', off, flush=True); answer(cookie)
try:
    while True:
        _, _, t, cookie, off, n = struct.unpack('>IHHQQI', get(28))
        if t == 0: answer(cookie, os.pread(fd, n, off))
        elif t == 1:
            d = get(n)
            if off < hi and off + n > lo: threading.Thread(target=held, args=(cookie, off, d), daemon=True).start()
            else: os.pwrite(fd, d, off); answer(cookie)
        elif t == 2: break
        else: answer(cookie)
except (EOFError, ConnectionError): pass
gone = True; print('client gone', flush=True)
