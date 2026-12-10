#!/bin/sh
# Runs inside the guest as root: log.sh
# The paths a recorded log takes: mount -o log of a new file system
# (the log is created), remount, and a mount of an image copied while
# mounted with a log (ro first, which replays to memory, then rw, which
# replays to disk).
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
cd /root/p/w0 || exit 1
[ -x mark ] || cc -o mark mark.c || exit 1
mkdir -p /mnt/l /mnt/c
echo "=== $(uname -v)"
R=$(sysctl -n kern.rawpartition | tr 0123 abcd)
for sz in in end; do
	i=l-$sz.img; c=c-$sz.img
	dd if=/dev/zero of=$i bs=1m count=64 2>/dev/null
	vndconfig vnd0 $i || exit 1
	case $sz in
	in)  newfs -O 2 /dev/rvnd0a > /dev/null ;;
	end) newfs -O 2 -s 32m /dev/rvnd0a > /dev/null ;;
	esac
	echo "== $sz"
	mount -o log /dev/vnd0a /mnt/l; echo "mount -o log rc=$?"
	mount | grep -c '/mnt/l .*log'
	./mark $i show | sed 's/^[^:]*: //'
	(cd /mnt/l && mkdir d && n=0 && while [ $n -lt 200 ]; do echo $n > d/f$n; n=$((n+1)); done &&
	    cp -R /usr/share/misc m && rm d/f1*)
	sync; sync
	mv /mnt/l/d /mnt/l/e; touch /mnt/l/e/new; rm -rf /mnt/l/m/terminfo*
	sync
	# Read the vnd device, not the backing file: vnd writes the file
	# below the page cache, so cp could return the superblock and cg 0
	# as mark read them right after the mount.
	dd if=/dev/rvnd0$R of=$c bs=64k 2>/dev/null
	(cd /mnt/l && find . | sort | cksum)
	umount /mnt/l; echo "umount rc=$?"
	fsck_ffs -n -f /dev/rvnd0a 2>&1 | grep -vE '^\*\*|files,'; echo "fsck done"
	mount -o log /dev/vnd0a /mnt/l; echo "remount -o log rc=$?"
	(cd /mnt/l && find . | sort | cksum); umount /mnt/l
	mount -o log /dev/vnd0a /mnt/l && mount -u -o rdonly /mnt/l; echo "mount -u ro rc=$?"
	mount -u -o rw /mnt/l; echo "mount -u rw rc=$?"; umount /mnt/l
	vndconfig -u vnd0
	# The copy was taken while mounted with a log.
	./mark $c show | sed 's/^[^:]*: //'
	vndconfig vnd1 $c || exit 1
	dmesg > d0
	mount -o ro /dev/vnd1a /mnt/c; echo "mount ro of copy rc=$?"
	(cd /mnt/c && find . | sort | cksum)
	umount /mnt/c
	mount /dev/vnd1a /mnt/c; echo "mount rw of copy rc=$?"
	(cd /mnt/c && find . | sort | cksum)
	umount /mnt/c
	dmesg | diff d0 - | grep '^>' | sed -E 's/^> (\[ *[0-9.]+\] )?//'
	fsck_ffs -n -f /dev/rvnd1a 2>&1 | grep -vE '^\*\*|files,'; echo "fsck done"
	vndconfig -u vnd1
	rm -f $i $c d0
done
