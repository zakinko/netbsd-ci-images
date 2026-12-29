# overcc.cmd: four processes overwrite files at the same time, with two snapshots, one made in between
for o in log; do for u in 1 2; do say "==== UFS$u $o"; nf -O$u -s 480m; mt -o $o; for i in 1 2 3 4; do dd if=/dev/urandom of=/mnt/f$i bs=64k count=128 2> /dev/null; cp /mnt/f$i /var/shm/a$i; done; sync
fc fss0 /mnt/s0; for i in 1 2 3 4; do dd if=/dev/urandom of=/mnt/f$i bs=64k count=128 conv=notrunc 2> /dev/null & done; wait; sync; for i in 1 2 3 4; do cp /mnt/f$i /var/shm/b$i; done
fc fss1 /mnt/s1; for r in 1 2 3; do for i in 1 2 3 4; do dd if=/dev/urandom of=/mnt/f$i bs=$((i * 16))k count=$((512 / i)) conv=notrunc 2> /dev/null & done; wait; sync; done; um; mt -o $o
for s in s0:a s1:b; do fssconfig fss0 /mnt /mnt/${s%:?}; mount -t ffs -r /dev/fss0 /snap; for i in 1 2 3 4; do cmp /var/shm/${s#*:}$i /snap/f$i && say "${s%:?} f$i unchanged"; done; umount /snap; fssconfig -u fss0; done
rm -f /mnt/s0 /mnt/s1; say "rm of the snapshots $?"; um; fs -n -f; done; done
