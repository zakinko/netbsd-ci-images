# openrm.sh  消した後も開いている file に同期で書き続ける中で、古い cleaner に掃除させる
[ "$1" != -u ] || shift
newfs_lfs -F "$@" /dev/r${D}d; mount_lfs -n /dev/${D}d /mnt
for i in $(jot 60); do dd if=/dev/zero of=/mnt/f$i bs=8k count=40; [ $((i % 6)) != 0 ] || sync; done
for i in $(jot 60); do [ $((i % 4)) = 0 ] || rm /mnt/f$i; done
umount /mnt; mount_lfs -n /dev/${D}d /mnt
for i in $(jot 15); do dd if=/dev/zero of=/mnt/f$((i * 4)) bs=8k count=100000 seek=39 conv=notrunc oflag=dsync & P="$P $!"; done
sleep 1; for i in $(jot 15); do rm /mnt/f$((i * 4)); done
/libexec/lfs_cleanerd -n 4 /mnt &
sleep 40; kill $P; sleep 2; sync; dmesg | grep -c 'TT copies'
