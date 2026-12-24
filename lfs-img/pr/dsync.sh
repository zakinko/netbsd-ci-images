# dsync.sh NEWFSARGS...  いくつもの file に同時に、同期で書き続ける。RM=1 なら途中で消す
newfs_lfs -F "$@" /dev/r${D}d; mount_lfs -n /dev/${D}d /mnt
for i in $(jot 15); do dd if=/dev/zero of=/mnt/f$i bs=8k count=40; done; sync
for i in $(jot 15); do dd if=/dev/zero of=/mnt/f$i bs=8k count=100000 seek=39 conv=notrunc oflag=dsync & P="$P $!"; done
sleep 1; [ -z "${RM:-}" ] || rm /mnt/f*
sleep 15; kill $P; sleep 2; sync
echo "T KASAN reports $(dmesg | grep -c 'ASan: Unauth')" > /dev/console
dmesg | grep -A9 -m1 'ASan: Unauth' > /dev/console
