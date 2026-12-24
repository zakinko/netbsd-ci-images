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
for i in $(jot 50); do
	case $((i % 3)) in
	0) rm /mnt/f$((i * 3)) ;;
	1) echo x >> /mnt/f$((i * 3)) ;;
	esac
done
for n in $(jot 5); do
	mkdir /mnt/d$n
	for i in $(jot 200); do echo $i > /mnt/d$n/$i; done
	dd if=/dev/zero of=/mnt/d$n/big bs=64k count=30
	[ $n -lt 2 ] || rm -r /mnt/d$((n - 1))
done
sync
