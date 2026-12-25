newfs_lfs -F "$@" /dev/r${D}d
mount -t lfs /dev/${D}d /mnt
[ ! -x /k/segs ] || { /k/segs /mnt ${SEGT:-60 5 60} > /dev/console 2>&1 & }
for i in $(jot 4000); do dd if=/dev/zero of=/mnt/s$i bs=8k count=1; done; sync
for i in $(jot 4000); do [ $((i % 4)) = 0 ] || rm /mnt/s$i; done; sync
df -k /mnt
for i in $(jot 20); do dd if=/dev/zero of=/mnt/b$i bs=64k count=16 || break; echo "wrote $i"; done
