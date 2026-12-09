#!/bin/sh
# Runs inside the guest as root: repro.sh <in|end> <mount options>
# newfs a UFS2 on a vnd, mark it as having a log with journal version
# and location 0, and mount it.  "in": the file system fills the vnd,
# so a log could only go inside it.  "end": the file system is half the
# vnd, so a log would fit after it.
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
cd /root/p/w0 || exit 1
[ -x mark ] || cc -o mark mark.c || exit 1
mkdir -p /mnt/w0
i=r-$1.img
dd if=/dev/zero of=$i bs=1m count=64 2>/dev/null
vndconfig vnd0 $i || exit 1
case $1 in
in)  newfs -O 2 /dev/rvnd0a > /dev/null ;;
end) newfs -O 2 -s 32m /dev/rvnd0a > /dev/null ;;
esac
vndconfig -u vnd0
./mark $i
cksum -a sha256 $i | sed 's/.*= /before: /'
vndconfig vnd0 $i || exit 1
sync; sleep 2
echo "=== $(uname -v)"
echo "mount -o $2"
mount -t ffs -o $2 /dev/vnd0a /mnt/w0; echo "mount rc=$?"
dmesg | tail -2
mount | grep /mnt/w0 && { umount /mnt/w0; echo "umount rc=$?"; }
vndconfig -u vnd0
./mark $i show
cksum -a sha256 $i | sed 's/.*= /after: /'
fsck_ffs -n -f $i 2>&1 | sed 's/^/fsck: /'
