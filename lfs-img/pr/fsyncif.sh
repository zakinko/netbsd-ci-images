# fsyncif.sh NEWFSARGS...  ifile に fsync(2) を繰り返す横で、cleaner に掃除させる
newfs_lfs -F "$@" /dev/r${D}d; mount_lfs -n /dev/${D}d /mnt
for i in $(jot 60); do dd if=/dev/zero of=/mnt/f$i bs=8k count=40; [ $((i % 6)) != 0 ] || sync; done
for i in $(jot 60); do [ $((i % 4)) = 0 ] || rm /mnt/f$i; done
umount /mnt; mount -t lfs /dev/${D}d /mnt
/k/fsyncif /mnt 2> /dev/console & P=$!
i=0; while [ $i -lt 60 ]; do i=$((i + 1)); dd if=/dev/zero of=/mnt/g bs=64k count=60; rm /mnt/g; sleep 1; done
echo "T fsyncif $(ps -ax | grep -c '[f]syncif')" > /dev/console
sysctl vfs.lfs.stats | grep -i clean > /dev/console
kill $P; sleep 2; sync
