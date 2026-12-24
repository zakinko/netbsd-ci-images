# dsync.sh NEWFSARGS...  いくつもの file に同時に、同期で書く
newfs_lfs -F "$@" /dev/r${D}d; mount_lfs -n /dev/${D}d /mnt
for i in $(jot 10); do dd if=/dev/zero of=/mnt/f$i bs=8k count=300 oflag=dsync & done; wait
echo "T KASAN reports $(dmesg | grep -c 'ASan: Unauth')" > /dev/console
dmesg | grep -A9 -m1 'ASan: Unauth' > /dev/console
