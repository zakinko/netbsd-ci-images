#!/bin/sh
# Make the volumes on DragonFly: dfly-make.sh OUT
set -e
h=$(cd $(dirname $0) && pwd); . $h/dfly-lib.sh; mkdir -p $1; o=$(cd $1 && pwd)
new() {	# name size
	truncate -s $2 $W/$1.img; vnconfig -c vn0 $W/$1.img
	newfs_hammer2 -L TEST /dev/vn0; mount_hammer2 /dev/vn0@TEST /mnt/a
}
fin() {	# name
	umount /mnt/a; fsck_hammer2 /dev/vn0 > $o/$1.fsck 2>&1 && echo "$1: fsck ok" || { echo "$1: fsck $?"; tail -5 $o/$1.fsck; }
	vnconfig -u vn0; zstd -q -T0 --rm $W/$1.img -o $o/$1.img.zst
}
new base 8G
cd /mnt/a
for c in none autozero lz4 zlib zlib:9; do d=c_$(echo $c | tr -d :); mkdir $d; hammer2 setcomp $c $d; done
for c in none crc32 xxhash64 sha192; do mkdir k_$c; hammer2 setcheck $c k_$c; done
$py $h/gen.py base /mnt/a
sync; cd /; hammer2 snapshot /mnt/a SNAP1
man /mnt/a $o/df.atsnap
$py $h/gen.py mutate /mnt/a; sync
cp /mnt/a/big/mix.700m /mnt/a/big/dedup; sync
umount /mnt/a; mount_hammer2 /dev/vn0@SNAP1 /mnt/a; man /mnt/a $o/df.SNAP1; umount /mnt/a
$py $h/manifest.py diff $o/df.atsnap $o/df.SNAP1 || true
mount_hammer2 /dev/vn0@TEST /mnt/a; man /mnt/a $o/df.TEST
hammer2 -s /mnt/a pfs-list; hammer2 volhdr /dev/vn0 | head -40; df -k /mnt/a
fin base
new aged 4G
$py $h/gen.py aged /mnt/a; hammer2 snapshot /mnt/a ASNAP
hammer2 bulkfree /mnt/a; rm /mnt/a/a001*; hammer2 bulkfree /mnt/a; sync
umount /mnt/a; mount_hammer2 /dev/vn0@ASNAP /mnt/a; man /mnt/a $o/df.asnap; umount /mnt/a
mount_hammer2 /dev/vn0@TEST /mnt/a; man /mnt/a $o/df.aged; df -k /mnt/a
fin aged
new empty 4G; fin empty
new crash 8G; fin crash
truncate -s 2G $W/m0.img; truncate -s 2G $W/m1.img; vnconfig -c vn0 $W/m0.img; vnconfig -c vn1 $W/m1.img
newfs_hammer2 -L TEST /dev/vn0 /dev/vn1; mount_hammer2 /dev/vn0:/dev/vn1@TEST /mnt/a
$py $h/gen.py aged /mnt/a; man /mnt/a $o/df.multi; df -k /mnt/a; umount /mnt/a
vnconfig -u vn0; vnconfig -u vn1; for i in 0 1; do zstd -q -T0 --rm $W/m$i.img -o $o/m$i.img.zst; done
ls -l $o
