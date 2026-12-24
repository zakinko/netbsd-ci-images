# openrm.sh  消した後も開いている file に同期で書き続ける中で、古い cleaner に掃除させる
[ "$1" != -u ] || shift
newfs_lfs -F "$@" /dev/r${D}d; mount_lfs -n /dev/${D}d /mnt
for i in $(jot 60); do dd if=/dev/zero of=/mnt/f$i bs=8k count=40; [ $((i % 6)) != 0 ] || sync; done
for i in $(jot 60); do [ $((i % 4)) = 0 ] || rm /mnt/f$i; done
umount /mnt; mount_lfs -n /dev/${D}d /mnt
for i in $(jot 6); do /k/syncw /mnt/f$((i * 4)) 40 2>> /var/shm/sw & P="$P $!"; done
sleep 1; /libexec/lfs_cleanerd -n 4 /mnt &
i=0; while [ $i -lt 40 ]; do i=$((i + 1)); dd if=/dev/zero of=/mnt/g bs=64k count=60; rm /mnt/g; sleep 1; done
echo "T writers $(ps -ax | grep -c '[s]yncw')" > /dev/console; cat /var/shm/sw > /dev/console
kill $P; sleep 2; sync; echo "T $(dmesg | grep -c 'TT ino.*by another') times gathered by another" > /dev/console
