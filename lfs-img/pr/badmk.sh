newfs_lfs -F -w 32 -B 131072 /dev/r${D}d
mount_lfs -n /dev/${D}d /mnt
for i in $(jot 200); do
	dd if=/dev/zero of=/mnt/f$i bs=8k count=20
	[ $((i % 5)) != 0 ] || sync
done
for i in $(jot 200); do [ $((i % 3)) = 0 ] || rm /mnt/f$i; done
sync
