# cut1.sh NEWFSARGS...  一つの file を縮めて、消す。もう一つは伸ばして、待ってから縮める
say() { echo "T $*" > /dev/console; }
chk() { fsck_lfs -n -f /dev/r${D}d > /var/shm/f 2>&1; say "$1 fsck $?"; grep -vE '^\*\*|^$' /var/shm/f | head > /dev/console; }
newfs_lfs -F "$@" /dev/r${D}d; mount_lfs -n /dev/${D}d /mnt
dd if=/dev/null of=/mnt/h bs=1 seek=20000000; sleep ${WAIT:-3}; dd if=/dev/null of=/mnt/h bs=1 seek=100; say "size $(wc -c < /mnt/h)"
dmesg | grep '^\[.*TT' > /dev/console; umount /mnt
newfs_lfs -F "$@" /dev/r${D}d; mount_lfs -n /dev/${D}d /mnt
dd if=/dev/zero of=/mnt/a bs=120000 count=1; sync; dd if=/dev/null of=/mnt/a bs=1 seek=100; umount /mnt; chk cut
mount_lfs -n /dev/${D}d /mnt; rm /mnt/a; umount /mnt; chk removed
