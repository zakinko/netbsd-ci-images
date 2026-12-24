newfs_lfs -F -w 64 /dev/r${D}d
mount -t lfs /dev/${D}d /mnt
dd if=/dev/zero of=/mnt/f bs=64k count=16
sync
