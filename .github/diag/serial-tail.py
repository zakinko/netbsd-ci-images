#!/usr/bin/env python3
"""Print what the guest read from and wrote to its UART after a marker.
usage: serial-tail.py TRACE MARKER   (trace: qemu -trace serial_read -trace serial_write)"""
import re, sys
ev = []
for l in open(sys.argv[1], errors="replace"):
    m = re.match(r"serial_(read|write).*?(?:addr 0x00 val|\[0x00\] (?:<-|->)) 0x([0-9a-f]+)", l)
    if m:
        ev.append((m.group(1)[0], int(m.group(2), 16)))
out = bytes(v for k, v in ev if k == "w")
pos = out.rfind(sys.argv[2].encode())
print("events", len(ev), "marker at byte", pos)
n = 0; start = 0
for i, (k, v) in enumerate(ev):
    if k == "w":
        if n == pos: start = i; break
        n += 1
seg = ev[start:]
line = ""
for k, v in seg[:4000]:
    c = chr(v) if 32 <= v < 127 else "\\x%02x" % v
    if k == "r":
        if line: print("W", line); line = ""
        print("R", c)
    else:
        line += c
if line: print("W", line[-600:])
