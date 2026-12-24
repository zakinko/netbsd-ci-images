# cleaner が詰めている segment に在る directory を消す
M=; [ "$1" != -u ] || { M=-u; shift; }
newfs_lfs -F "$@" /dev/r${D}d
mount_lfs -n /dev/${D}d /mnt
for i in $(jot 150); do
	mkdir /mnt/d$i
	for n in $(jot 20); do : > /mnt/d$i/a_name_that_takes_some_room_$n; done
	dd if=/dev/zero of=/mnt/f$i bs=$((3000 + i * 40)) count=50
	rm /mnt/d$i/*
	[ $((i % 10)) != 0 ] || sync
done
for i in $(jot 150); do [ $((i % 3)) = 0 ] || rm /mnt/f$i; done
umount /mnt
mount_lfs $M /dev/${D}d /mnt
for i in $(jot 150); do rmdir /mnt/d$i; done
sync; sleep 3
for i in $(jot 40); do dd if=/dev/zero of=/mnt/g$i bs=64k count=10; done
sync
