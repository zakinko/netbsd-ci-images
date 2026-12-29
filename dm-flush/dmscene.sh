#!/bin/sh
# dmscene.sh: dm with several things at once, with errors, and by its other names.
# sd0 fails flushes from now on (disks.py)
PATH=/sbin:/usr/sbin:/bin:/usr/bin:/root
bad=0
is () { if [ "$2" = "$3" ]; then echo "ok   $1: $2"; else echo "BAD  $1: $2, not $3"; bad=1; fi; }
sum () { cksum < "$1" | cut -d' ' -f1; }
uname -v; cksum /root/dm.kmod $(sysctl -n kern.module.path)/dm/dm.kmod
dd if=/dev/urandom of=r bs=64k count=48 2>/dev/null
echo "0 6100 linear /dev/sd2d 0" | dmsetup create lin
echo "0 12288 striped 2 64 /dev/sd0d 0 /dev/sd1d 0" | dmsetup create two
echo "0 12288 striped 2 64 /dev/sd3d 0 /dev/sd4d 0" | dmsetup create good
(echo "0 1000 linear /dev/sd2d 8192"; echo "1000 1000 error") | dmsetup create err

echo "== names: the block device, the raw one, dm-N"
for d in /dev/mapper/two /dev/mapper/rtwo; do
	dkctl $d synccache force 2>/dev/null; is "flush of $d" $? 1; done
for d in /dev/mapper/good /dev/mapper/rgood /dev/mapper/lin; do
	dkctl $d synccache force; is "flush of $d" $? 0; done
for d in lin rlin; do
	is "bytes of $d to the end" $(dd if=/dev/mapper/$d bs=64k 2>/dev/null | wc -c) $((6100 * 512))
	is "bytes of $d, blocks of 3k" $(dd if=/dev/mapper/$d bs=3k 2>/dev/null | wc -c) $((6100 * 512)); done

echo "== the end in writes, and an error target after a good one"
dd if=r of=/dev/mapper/rlin bs=64k 2>&1 | grep -c -v records
is "what was written across the end" "$(dd if=/dev/mapper/rlin bs=64k 2>/dev/null | cksum)" "$(dd if=r bs=512 count=6100 2>/dev/null | cksum)"
dd if=/dev/mapper/rerr of=/dev/null bs=64k count=100 2>&1 | head -1
is "read of the good part" $(dd if=/dev/mapper/rerr bs=500 count=0 2>/dev/null; dd if=/dev/mapper/rerr bs=512 count=1000 2>/dev/null | wc -c) 512000
dd if=/dev/mapper/rerr of=/dev/null bs=512 skip=1000 count=1 2>/dev/null; is "read of the bad part" $? 1

echo "== at once, ${1:-60} seconds"
end=$(($(date +%s) + ${1:-60}))
w () {	# device offset(64k): writes and reads 8 blocks of its own
	n=0; while [ $(date +%s) -lt $end ]; do
		dd if=r of=$1 bs=64k skip=$((n % 32)) seek=$2 count=8 conv=notrunc 2>/dev/null || echo "BAD write $1"
		a=$(dd if=$1 bs=64k skip=$2 count=8 2>/dev/null | cksum); b=$(dd if=r bs=64k skip=$((n % 32)) count=8 2>/dev/null | cksum)
		[ "$a" = "$b" ] || echo "BAD contents $1 $2"
		n=$((n + 1)); done; echo "writer of $1 at $2: $n rounds"; }
e () { n=0; while [ $(date +%s) -lt $end ]; do c=$(dd if=$1 bs=48k 2>/dev/null | wc -c); [ $c -eq $2 ] || echo "BAD end of $1: $c"; n=$((n + 1)); done; echo "reader to the end of $1: $n rounds"; }
f () { n=0; while [ $(date +%s) -lt $end ]; do dkctl $1 synccache force 2>/dev/null; [ $? -eq $2 ] || echo "BAD flush $1"; n=$((n + 1)); done; echo "flusher of $1: $n rounds"; }
{ w /dev/mapper/rgood 0 & w /dev/mapper/rgood 20 & w /dev/mapper/rtwo 4 & w /dev/mapper/rlin 10 &
e /dev/mapper/rlin $((6100 * 512)) & f /dev/mapper/rgood 0 & f /dev/mapper/rtwo 1 & wait; } > at 2>&1
cat at; grep -q BAD at && bad=1
for t in lin two good err; do dmsetup remove $t || bad=1; done
modunload dm; is "unload" $? 0
dmesg | grep -v MDKASAN | grep -i -E "panic|assert|ASan|lock error" && bad=1
echo "result $bad"
