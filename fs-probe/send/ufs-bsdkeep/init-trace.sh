#!/bin/sh
# As init: what happens to the first indirect block of a new file
mount -t proc proc /proc; mount -t sysfs sys /sys; mount -t devtmpfs dev /dev 2> /dev/null; mount -t tmpfs run /run
T=/sys/kernel/tracing; mount -t tracefs t $T; echo "S events $(ls $T/events | wc -l)"; echo 40000 > $T/buffer_size_kb
a=$(sed 's/.*frag=\([0-9]*\).*/\1/' /proc/cmdline); s=$((a * 4))
for e in block_dirty_buffer; do echo "sector >= $a && sector < $((a + 8))" > $T/events/block/$e/filter; echo 1 > $T/events/block/$e/enable; done
for e in block_bio_queue block_rq_complete; do echo "sector < $((s + 32)) && sector >= $((s - 256))" > $T/events/block/$e/filter; echo 1 > $T/events/block/$e/enable; done
M=/run/m; mkdir $M; mount -t ufs -o ufstype=ufs2 /dev/vdb $M
look() { python3 -c '
import os, sys
a = int(sys.argv[1]) * 2048
f = os.open("/dev/vdb", os.O_RDONLY); r = []
import mmap
g = os.open("/dev/vdb", os.O_RDONLY | os.O_DIRECT); m = mmap.mmap(-1, 65536)
b = os.pread(f, 16384, a); os.preadv(g, [m], a // 65536 * 65536); d = m[a % 65536:a % 65536 + 16384]
c = lambda x: [sum(x[i + j:i + j + 8] != bytes(8) for j in range(0, 2048, 8)) for i in range(0, 16384, 2048)]
print("S", sys.argv[2], "cache", c(b), "disk", c(d))' $a "$1"; }
python3 -c '
f = open("/run/m/fill", "wb", buffering=0); b = bytes(1 << 20)
for i in range(40): f.write(b)'
look written; sync; look synced; echo 3 > /proc/sys/vm/drop_caches; look dropped
umount $M; look unmounted
echo 0 > $T/tracing_on
echo "S trace $(wc -l < $T/trace)"; grep -v '^#' $T/trace | awk '{k = $5 $6 $7 $8 $9 $10 $11; if (k != l || n++ < 2) {print "S T", $0; if (++t > 700) exit} if (k != l) n = 0; l = k}'
echo "S done"; sync; echo o > /proc/sysrq-trigger; sleep 60
