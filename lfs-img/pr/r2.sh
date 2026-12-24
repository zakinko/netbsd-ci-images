newfs_lfs -F -B 131072 -w 32 /dev/r${D}d
mount -t lfs /dev/${D}d /mnt
for i in $(jot 60); do
	dd if=/dev/zero of=/mnt/fill$i bs=64k count=16 || break
done
sync
for i in $(jot ${1:-200}); do mkdir /mnt/d$i; done
