newfs_lfs -F -w 64 "$@" /dev/r${D}d
mount -t lfs /dev/${D}d /mnt
cp -R /usr/share/zoneinfo /mnt
dd if=/dev/zero of=/mnt/big bs=64k count=320
sync
