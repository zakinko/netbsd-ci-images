newfs_lfs -F "$@" /dev/r${D}d
mount -t lfs /dev/${D}d /mnt
for i in $(jot 100); do echo $i > /mnt/$i; done
sync
rm /mnt/*
sync
echo "T reports $(dmesg | grep -c 'ASan: Un')"
