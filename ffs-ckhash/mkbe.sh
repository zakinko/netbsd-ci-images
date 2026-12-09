#!/bin/sh
# Runs inside the guest as root, with the fsck_ffs under test installed
# or named by FSCK=:
#   mkbe.sh
# Converts the FreeBSD images to big-endian with fsck_ffs -B be, for
# ck.sh with BO=be, and says whether the converted ones are clean.
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
cd /root/p/ck || exit 1
FSCK=${FSCK:-fsck_ffs}
for i in plain eaonly ufs1; do
	xz -dc $i.img.xz > be.img || exit 1
	$FSCK -B be -f -y be.img > be.out 2>&1; rc=$?; echo "$i: fsck_ffs -B be rc=$rc"; tail -3 be.out
	[ $rc = 0 ] && grep -q "CONVERT TO BIG ENDIAN? yes" be.out || exit 1
	echo "$i: fsck_ffs -f -n: $($FSCK -f -n be.img 2>&1 | grep -vE '^\*\* |^$|DIOCGDINFO|character device' | tr '\n' ' ')"
	xz -c be.img > $i-be.img.xz || exit 1
done
rm -f be.img be.out
