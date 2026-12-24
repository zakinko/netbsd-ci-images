newfs_lfs -F -w 32 -B 131072 /dev/r${D}d
mount -t lfs /dev/${D}d /mnt
for i in $(jot 200); do
	dd if=/dev/zero of=/mnt/f$i bs=8k count=20
	[ $((i % 5)) != 0 ] || sync
done
for i in $(jot 200); do [ $((i % 3)) = 0 ] || rm /mnt/f$i; done
umount /mnt
S=/var/shm/s
for i in $(jot 40 20); do
	dd if=/dev/r${D}d of=$S bs=512 skip=$((i * 256)) count=1
	printf '\360\377\377\177' | dd of=$S bs=1 seek=56 conv=notrunc
	dd if=$S of=/dev/r${D}d bs=512 seek=$((i * 256)) count=1
done
mount -t lfs /dev/${D}d /mnt
for i in $(jot 100); do dd if=/dev/zero of=/mnt/g$i bs=8k count=20; done
sync; sleep 10
