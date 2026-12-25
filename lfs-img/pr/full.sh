OP=$1; shift; [ $OP != ln ] || OP='ln -s x'
newfs_lfs -F -B 131072 "$@" /dev/r${D}d
mount -t lfs /dev/${D}d /mnt
[ ! -x /k/segs ] || { /k/segs /mnt ${SEGT:-60 5 60} > /dev/console 2>&1 & }
for i in $(jot 60); do
	dd if=/dev/zero of=/mnt/fill$i bs=64k count=16 || break
done
sync
n=0
for i in $(jot 6000); do
	$OP /mnt/d$i || n=$((n + 1))
	[ $n -lt 40 ] || break
done
