#!/bin/sh
# Runs inside the guest as root: copies.sh
# An image of an FFS mounted with -o log, copied in different ways while
# it is mounted, then checked twice: fsck_ffs -f -y on a scratch copy (fsck replays
# the log in memory, no kernel replay), then after a rw mount and umount
# (the kernel replays the log to disk).  The question is whether the
# SUMMARY INFORMATION BAD seen after the kernel replay comes from the way
# the image was copied or from the replay.
#
# The image lives in a file on /root/p and is attached with vnd.  vnd
# writes to that file with VOP_BMAP/VOP_STRATEGY, below the page cache,
# while cp reads it through the page cache, so the copies are compared
# with a read of /dev/rvnd0d taken at the same moment.
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
cd /root/p/w0 || exit 1
[ -x mark ] || cc -o mark mark.c || exit 1
mkdir -p /mnt/l /mnt/c
echo "=== $(uname -v)"
echo "ncpu=$(sysctl -n hw.ncpu) physmem=$(sysctl -n hw.physmem64)"
dmesg | grep -E '^(wd|ld|sd)1' | sed -E 's/^\[ *[0-9.]+\] //' | sort -u | head -4
mount | grep ' /root/p '
R=$(sysctl -n kern.rawpartition | tr 0123 abcd)

fsck_say() {
	# One line: what fsck_ffs -n -f said, the phase headers and the
	# totals dropped.
	o=$(fsck_ffs -n -f /dev/rvnd1a 2>&1 | grep -vE '^\*\*|files,|^$|SALVAGE\?|FIX\?|CLEAR\?|RECONNECT\?|ADJUST\?|REMOVE\?' | tr '\n' '|')
	echo "${o:-clean}"
}

check() {	# check <label> <copy>
	./mark $2 show >/dev/null || { echo "$1: not of this byte order"; return; }
	# fsck_ffs -n does not replay; let it replay with -y on a copy.
	cp $2 y.img; vndconfig vnd1 y.img || exit 1
	o=$(fsck_ffs -f -y /dev/rvnd1a 2>&1 | grep -vE '^\*\*|files,|^$|SALVAGE\?|FIX\?|CLEAR\?|RECONNECT\?|ADJUST\?|REMOVE\?|MARKED CLEAN|MODIFIED' | tr '\n' '|')
	echo "$1 fsck-replay: ${o:-clean}"
	vndconfig -u vnd1; rm -f y.img
	vndconfig vnd1 $2 || exit 1
	mount /dev/vnd1a /mnt/c; m=$?
	n=$(cd /mnt/c && find . | wc -l | tr -d ' ')
	umount /mnt/c
	echo "$1 kernel-replay: mount rc=$m entries=$n: $(fsck_say)"
	vndconfig -u vnd1
}

blocks() {	# differing 64k blocks between two files
	cmp -l $1 $2 2>/dev/null | awk '{ b = int(($1 - 1) / 65536); if (!(b in s)) { s[b] = 1; n++; l = l " " b } } END { print n + 0 " blocks:" l }'
}

setup() {	# setup <in|end> [mark]
	i=l.img
	dd if=/dev/zero of=$i bs=1m count=64 2>/dev/null
	vndconfig vnd0 $i || exit 1
	case $1 in
	in)  newfs -O 2 /dev/rvnd0a > /dev/null ;;
	end) newfs -O 2 -s 32m /dev/rvnd0a > /dev/null ;;
	esac
	mount -o log /dev/vnd0a /mnt/l || exit 1
	# log.sh read the superblock of the backing file here, through
	# the page cache, before writing anything.
	[ "$2" = mark ] && ./mark $i show > /dev/null
	(cd /mnt/l && mkdir d && n=0 && while [ $n -lt 200 ]; do echo $n > d/f$n; n=$((n+1)); done &&
	    cp -R /usr/share/misc m && rm d/f1*)
	sync; sync
	mv /mnt/l/d /mnt/l/e; touch /mnt/l/e/new; rm -rf /mnt/l/m/terminfo*
	sync
}

teardown() {
	umount /mnt/l 2>/dev/null
	vndconfig -u vnd0
	rm -f l.img c*.img y.img
}

for sz in in end; do
	echo "== $sz"
	for k in 1 2 3; do
		# As log.sh did: mark read the backing file after mount -o log.
		setup $sz mark
		cp l.img c1.img
		dd if=/dev/rvnd0$R of=c2.img bs=64k 2>/dev/null
		echo "mark-cp$k: cp vs rvnd0: $(blocks c1.img c2.img)"
		check mark-cp$k c1.img
		check mark-rvnd$k c2.img
		teardown
	done
	for k in 1 2 3; do
		# As log.sh did it: cp of the backing file, then a read of the
		# vnd device and a second cp, all while mounted.
		setup $sz
		cp l.img c1.img
		dd if=/dev/rvnd0$R of=c2.img bs=64k 2>/dev/null
		cp l.img c3.img
		echo "cp$k: cp vs rvnd0: $(blocks c1.img c2.img)"
		echo "cp$k: cp vs cp again: $(blocks c1.img c3.img)"
		check cp$k c1.img
		check rvnd$k c2.img
		teardown
	done

	# Nothing written for a minute (past the syncer's 30 s) before cp.
	setup $sz
	sleep 60
	cp l.img c1.img
	dd if=/dev/rvnd0$R of=c2.img bs=64k 2>/dev/null
	echo "quiet: cp vs rvnd0: $(blocks c1.img c2.img)"
	check quiet-cp c1.img
	check quiet-rvnd c2.img
	teardown

	# fss(4): the file system is suspended while the snapshot is taken,
	# so the copy is of one instant.
	setup $sz
	rm -f /root/p/fss.bs
	if fssconfig -c fss0 /mnt/l /root/p/fss.bs; then
		dd if=/dev/rfss0 of=c1.img bs=64k 2>/dev/null
		fssconfig -u fss0
		check fss c1.img
	else
		echo "fss: fssconfig failed"
	fi
	rm -f /root/p/fss.bs
	teardown

	# Control: cp after the umount.
	setup $sz
	umount /mnt/l
	cp l.img c1.img
	echo "umount-cp: $(./mark c1.img show | sed 's/^[^:]*: //')"
	check umount-cp c1.img
	teardown
done
