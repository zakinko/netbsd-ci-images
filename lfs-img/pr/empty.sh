newfs_lfs -F "$@" /dev/r${D}d
mount -t lfs /dev/${D}d /mnt
