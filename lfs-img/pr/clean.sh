newfs_lfs -F -B 131072 "$@" /dev/r${D}d
mount -t lfs /dev/${D}d /mnt
n=0
while [ $n -lt 14 ]; do
	mkdir /mnt/r$n
	for i in $(jot 40); do
		dd if=/dev/urandom of=/mnt/r$n/$i bs=4k count=80
	done
	sync; sleep 1
	for i in $(jot 35); do rm /mnt/r$n/$i; done
	sync; sleep 2
	n=$((n + 1))
done
