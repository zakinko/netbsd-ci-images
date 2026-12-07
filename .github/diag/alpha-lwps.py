#!/usr/bin/env python3
"""List every LWP of a NetBSD/alpha guest through the QEMU monitor, with its
wait message and the kernel text addresses found on its stack.
usage: dbg.py MONPORT SYMBOLS [stackdepth]"""
import socket, sys, re, struct, bisect

mon, symf = int(sys.argv[1]), sys.argv[2]
depth = int(sys.argv[3]) if len(sys.argv) > 3 else 40
K0 = 0xfffffc0000000000
syms = []
for l in open(symf):
    p = l.split()
    if len(p) == 3:
        syms.append((int(p[0], 16), p[1], p[2]))
syms.sort()
addrs = [a for a, _, _ in syms]
byname = {n: a for a, _, n in syms}
text_lo = byname["kernel_text"]; text_hi = max(a for a,t,_ in syms if t in "Tt") + 0x400

def sym(a):
    i = bisect.bisect_right(addrs, a) - 1
    if i < 0: return hex(a)
    return "%s+0x%x" % (syms[i][2], a - syms[i][0])

s = socket.create_connection(("127.0.0.1", mon)); s.settimeout(5)
def cmd(c):
    s.sendall(c.encode() + b"\r\n")
    buf = b""
    while not buf.rstrip().endswith(b"(qemu)") or buf.count(b"(qemu)") < 1 or c.encode()[:4] not in buf:
        try: d = s.recv(65536)
        except socket.timeout: break
        if not d: break
        buf += d
    return buf.decode("latin1")
try: s.recv(65536)
except socket.timeout: pass

def mem(va, n):
    """read n bytes at K0SEG address va"""
    assert va >= K0, hex(va)
    pa = va - K0
    words = (n + 7) // 8
    out = b""
    r = cmd("xp /%dgx 0x%x" % (words, pa))
    for line in r.splitlines():
        m = re.match(r"^\s*([0-9a-f]+):((?:\s+0x[0-9a-f]{16})+)", line)
        if m:
            for w in m.group(2).split():
                out += struct.pack("<Q", int(w, 16))
    return out[:n]
def q(va): return struct.unpack("<Q", mem(va, 8))[0]
def cstr(va, n=32):
    if va < K0: return None
    b = mem(va, n).split(b"\0")[0]
    if 0 < len(b) < n and all(32 <= c < 127 for c in b): return b.decode()
    return None

if "nostop" not in sys.argv: cmd("stop")
LSZ = 1536
alllwp, lwp0, proc0 = byname["alllwp"], byname["lwp0"], byname["proc0"]
first = q(alllwp)
fb = mem(first, LSZ)
W = lambda b, o: struct.unpack_from("<Q", b, o)[0]
o_prev = next(o for o in range(0, LSZ, 8) if W(fb, o) == alllwp)
o_next = o_prev - 8
l0 = mem(lwp0, LSZ)
o_proc = next(o for o in range(0, LSZ, 8) if W(l0, o) == proc0)
p0 = mem(proc0, 2048)
o_comm = p0.find(b"system\0")
print("offsets: l_list=%d l_proc=%d p_comm=%d" % (o_next, o_proc, o_comm))
lw = first; n = 0
while lw and n < 300:
    b = mem(lw, LSZ)
    pr = W(b, o_proc)
    comm = cstr(pr + o_comm, 24) if pr >= K0 else "?"
    strs = []
    for o in (240, 272):
        v = W(b, o)
        if text_hi <= v < K0 + 0x4000000:
            t = cstr(v, 24)
            if t: strs.append("%d:%s" % (o, t))
    print("lwp %x proc %x %-10s %s" % (lw, pr, comm, " ".join(strs)))
    if depth and not (comm == "system" and " ".join(strs) in ("240:cv", "240:sched")):
        # pcb pointer: a K0SEG word whose target begins with a ksp inside the same 16K uarea
        for o in range(0, LSZ, 8):
            v = W(b, o)
            if v >= K0 and v & 0x1fff == 0:
                ksp = q(v)
                if v < ksp < v + 0x4000:
                    st = mem(ksp, min(v + 0x4000 - ksp, depth * 64))
                    out = []
                    for i in range(0, len(st), 8):
                        x = W(st, i)
                        if text_lo <= x < text_hi: out.append(sym(x))
                    print("    stack@%d: %s" % (o, " < ".join(out[:depth])))
                    break
    lw = W(b, o_next); n += 1
if "msgbuf" in sys.argv:
    mp = q(byname["msgbufp"])
    magic, bufx, bufr, bufs = struct.unpack("<4q", mem(mp, 32))
    print("msgbuf %x magic=%x bufx=%d bufs=%d" % (mp, magic, bufx, bufs))
    n = min(bufs, 6000)
    start = (bufx - n) % bufs
    data = b""
    for a in ([(start, bufs - start), (0, n - (bufs - start))] if start + n > bufs else [(start, n)]):
        o = 0
        while o < a[1]:
            c = min(1024, a[1] - o)
            data += mem(mp + 32 + a[0] + o, c); o += c
    print("---- msgbuf tail ----")
    print(repr(data.decode("latin1"))[1:-1].replace("\\n", "\\n\n"))
if "nostop" not in sys.argv: cmd("cont")
