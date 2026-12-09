#!/bin/sh
# Runs inside the guest as root: t7z.sh <label>
# A FreeBSD UFS2 that says it has a log, with journal version and
# location 0, mounted ro,force.  This is what poke's wapbl wrote on
# images of the other byte order before it stopped swapping the two
# single-byte fields, and hppa with v6 went down on it.
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
P=/root/p/ck; cd $P || exit 1
cc -o poke poke.c || exit 1
mkdir -p t7z /mnt/p
echo "=== $1: $(uname -v)"
i=t7z/$1.img; xz -dc plain.img.xz > $i
./poke $i wapbl0; ./poke $i flags
vndconfig vnd1 $i || exit 1
sync; sleep 2
mount -t ffs -o ro,force /dev/vnd1a /mnt/p; echo "mount ro,force rc=$?"
dmesg | tail -3
umount /mnt/p; echo "umount rc=$?"; vndconfig -u vnd1
