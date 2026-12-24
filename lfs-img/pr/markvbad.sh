newfs_lfs -F "$@" /dev/r${D}d; mount_lfs -n /dev/${D}d /mnt
dd if=/dev/zero of=/mnt/f bs=64k count=20; sync; sync; umount /mnt; mount_lfs -n /dev/${D}d /mnt
for l in 0 -12; do echo "T lbn $l" > /dev/console; /k/markvbad /mnt /mnt/f $l > /dev/console 2>&1; done
(echo x >> /mnt/f; dd if=/mnt/f of=/dev/null bs=64k; sync; echo done > /var/shm/ok) & for i in $(jot 20); do [ -f /var/shm/ok ] || sleep 1; done
[ -f /var/shm/ok ] || { echo "T STUCK" > /dev/console; ps -axo pid,wchan,command | grep -v ' \[system\]' | tail -4 > /dev/console; sleep 1; echo CRASHNOW > /dev/console; sleep 9; }
