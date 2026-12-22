#!/bin/bash
# Read volumes with kusumi's hammer2-fuse, which shares no code with the
# module, and with his fsck.  fuse-read.sh ENVDIR IMAGE LABEL WANT [IMAGE2]
e=$(realpath $1); m=$(mktemp -d); h=$(dirname $0)
l=$(sudo losetup -r -f --show $2); [ -z "$5" ] || l2=$(sudo losetup -r -f --show $5)
sudo $e/bin/fsck_hammer2 -b $l ${l2:+$l2} > $m.fsck 2>&1 && echo "kusumi fsck ok: $2" || { echo "!! kusumi fsck $2: $?"; tail -5 $m.fsck; }
sudo $e/bin/hammer2-fuse $l${l2:+:$l2}@$3 $m; sleep 1
rc=0
if mountpoint -q $m; then
	sudo python3 $h/manifest.py make $m > $m.list; echo "-- fuse $2@$3 | $4"
	python3 $h/manifest.py diff $4 $m.list || rc=1
	[ -z "$KEEP" ] || cp $m.list $KEEP
	sudo umount $m
else
	echo "!! hammer2-fuse did not mount $2@$3"; rc=1
fi
sudo losetup -d $l; [ -z "$l2" ] || sudo losetup -d $l2
exit $rc
