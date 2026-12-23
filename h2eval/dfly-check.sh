#!/bin/sh
# Look at volumes written on Linux: dfly-check.sh DIR
# For NAME.img.zst: NAME.want.LABEL is the list each label must match,
# NAME.acks the promises of a cut volume, keep.ref its untouched files.
h=$(cd $(dirname $0) && pwd); . $h/dfly-lib.sh; cd $1; rc=0
bad() { echo "!! $*"; rc=1; }
# The other volume headers may name blocks that have been used again since,
# so the verdict is the newest one's and the rest is only told.
look() {
	fsck_hammer2 -b /dev/vn0 > $1 2>&1 && echo "$2 ok" || { bad "$2: $?"; grep -iE 'err|fail|mismatch|bad' $1 | head -8; }
	fsck_hammer2 /dev/vn0 > $1.all 2>&1 || echo "   ($2 with the older headers: $?)"
}
for z in *.img.zst; do
	n=${z%.img.zst}; echo "== $n"
	unz $z $W/x.img; vnconfig -c vn0 $W/x.img || { bad "$n vn"; continue; }
	look $n.fsck1 fsck
	for w in $n.want.*; do
		[ -f $w ] || continue
		l=${w##*.}
		mount_hammer2 /dev/vn0@$l /mnt/a || { bad "$n@$l does not mount"; continue; }
		man /mnt/a $n.dfgot.$l; echo "-- $n@$l"
		$py $h/manifest.py diff $w $n.dfgot.$l || rc=1
		umount /mnt/a
	done
	mount_hammer2 /dev/vn0@TEST /mnt/a || { bad "$n does not mount"; vnconfig -u vn0; rm -f /var/h2/x.img; continue; }
	if [ -f $n.acks ]; then
		$py $h/crashck.py /mnt/a/crash $n.acks || bad "$n promises"
		man /mnt/a/keep $W/k; $py $h/manifest.py diff keep.ref $W/k || bad "$n keep"
	fi
	if [ $n = f ]; then	# as full as Linux left it, where nothing can be removed
		mkdir /mnt/a/full && rmdir /mnt/a/full; df -k /mnt/a | tail -1
		(cd /mnt/a/f && ls | grep '^A1' | xargs rm) 2>&1 | head -3; sync
		echo "rm of A1.* on the full volume, on DragonFly: $(ls /mnt/a/f | grep -c '^A1') files left"
	fi
	mkdir /mnt/a/from-dfly; dd if=/dev/random of=/mnt/a/from-dfly/x bs=1m count=60 2>/dev/null || echo "write refused: $(df -k /mnt/a | tail -1)"
	hammer2 bulkfree /mnt/a > $W/bf 2>&1 || bad "$n bulkfree"
	# A block in use that the freemap said was free: ERR(00) and ERR(01).
	dmesg | tail -30 | grep -E 'ERR\(0[01]\)' | tail -2 | sed 's/^/   freemap: /'
	hammer2 bulkfree /mnt/a > $W/bf 2>&1 || bad "$n bulkfree"
	man /mnt/a $W/m2; df -k /mnt/a | tail -1
	umount /mnt/a || bad "$n umount"
	if [ $n = f ]; then grep -v '^f/A1' $n.want.TEST > $W/w; mv $W/w $n.want.TEST; fi
	if [ -f $n.want.TEST ]; then $py $h/manifest.py diff $n.want.TEST $W/m2 "$([ $n = f ] && echo type,size,data)" from-dfly || rc=1; fi
	look $n.fsck2 "fsck after writing"
	vnconfig -u vn0; rm -f /var/h2/x.img
done
echo "== kernel"; dmesg | grep -iE 'hammer2|chain|panic|CHECK' | sort | uniq -c | sort -rn | head -40
if [ -f f.want.TEST ]; then
	echo "== a volume and its copy, both mounted"	# job-craft.sh does the same on Linux
	truncate -s 1G $W/a.img; newfs_hammer2 -L TEST $W/a.img > /dev/null || bad newfs
	vnconfig -c vn0 $W/a.img; mount_hammer2 /dev/vn0@TEST /mnt/a; echo seed > /mnt/a/seed; umount /mnt/a; vnconfig -u vn0
	cp $W/a.img $W/b.img; mkdir -p /mnt/b
	vnconfig -c vn0 $W/a.img; vnconfig -c vn1 $W/b.img
	mount_hammer2 /dev/vn1@TEST /mnt/b; echo only-in-b > /mnt/b/who; umount /mnt/b
	mount_hammer2 /dev/vn0@TEST /mnt/a; echo only-in-a > /mnt/a/who; umount /mnt/a
	mount_hammer2 /dev/vn0@TEST /mnt/a; echo "mount a: $?"; mount_hammer2 /dev/vn1@TEST /mnt/b; echo "mount b: $?"
	# DragonFly 6.4.2 refuses the second mount as Linux does, and then the
	# first one never answers.  A process stuck there cannot be killed, so
	# this comes last and is left as it is.
	cat /mnt/a/who > $W/who 2>&1 & c=$!
	sleep 30; if kill -0 $c 2>/dev/null; then echo "reading a file of a: no answer in 30 seconds"
	else echo "a says: $(cat $W/who)"; umount /mnt/b; umount /mnt/a; fi
fi
exit $rc
