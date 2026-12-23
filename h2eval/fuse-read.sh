#!/bin/bash
# Read volumes with kusumi's hammer2-fuse, which shares no code with the
# module, and with his fsck.  fuse-read.sh ENVDIR IMAGE LABEL WANT [IMAGE2]
e=$(realpath $1); m=$(mktemp -d); h=$(dirname $0)
l=$(sudo losetup -r -f --show $2); [ -z "$5" ] || l2=$(sudo losetup -r -f --show $5)
sudo $e/bin/fsck_hammer2 -b $l${l2:+:$l2} > $m.fsck 2>&1 && echo "kusumi fsck ok: $2" ||
if grep -aq 'Bad HAMMER2_CHECK_SHA192' $m.fsck; then
	# his verify_media() compares the unfolded sha256; the format folds the last
	# two words (hammer2_chain.c), so it refuses every such block.
	echo "kusumi fsck $2: stopped at a SHA192 block, his bug"
else echo "!! kusumi fsck $2"; tr '\r' '\n' < $m.fsck | grep -v 'blockref (' | tail -5 | cut -c1-200; fi
sudo $e/bin/hammer2-fuse $l${l2:+:$l2}@$3 $m; sleep 1
rc=0
for i in $(seq 20); do sudo mountpoint -q $m && break; sleep 1; done
if sudo mountpoint -q $m; then
	sudo python3 $h/manifest.py make $m > $m.list; echo "-- fuse $2@$3 | $4"
	# He gives whole seconds and nine mode bits, lists no SHA192 directory,
	# refuses a directory with a name that is not UTF-8 (names) and cuts a
	# symlink of 1000 bytes (links).
	cp $m.list out/fuse.$(basename $2 .img).$3
	python3 $h/manifest.py diff $4 $m.list type,uid,gid,nlink,size,data,ino k_sha192,names,links || rc=1
	[ -z "$KEEP" ] || cp $m.list $KEEP
	sudo umount $m
else
	echo "!! hammer2-fuse did not mount $2@$3"; rc=1
fi
sudo losetup -d $l; [ -z "$l2" ] || sudo losetup -d $l2
exit $rc
