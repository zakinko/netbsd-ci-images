M=; [ "$1" != -u ] || { M=-u; shift; }
newfs_lfs -F "$@" /dev/r${D}d
mount_lfs -n /dev/${D}d /mnt
for i in $(jot 150); do
	dd if=/dev/zero of=/mnt/f$i bs=$((3000 + i * 40)) count=50
	[ $((i % 10)) != 0 ] || sync
done
for i in $(jot 150); do [ $((i % 3)) = 0 ] || rm /mnt/f$i; done
umount /mnt
mount_lfs $M /dev/${D}d /mnt
sleep 5
for i in $(jot 50); do rm /mnt/f$((i * 3)); done
for i in $(jot 200); do dd if=/dev/zero of=/mnt/g$i bs=8k count=10; done
sync
