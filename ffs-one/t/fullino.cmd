# fullino.cmd: the space is used up by the copies for a snapshot, the directory has been copied and the inode has not: rm of a small file, and with
# S=1 of the snapshot after it. U: 1 2, L: log nolog
for u in ${U:-1 2}; do for l in ${L:-nolog log}; do say "==== UFS$u $l"; nf -O$u -s 64m; mt -o $l; mkdir /mnt/a; i=0; while [ $i -lt 400 ]; do echo x > /mnt/a/$i; i=$((i + 1)); done; dd if=/dev/zero of=/mnt/old bs=64k count=600 2> /dev/null; sync; fc fss0 /mnt/s0; rm /mnt/a/0; sync; sleep 1
for b in 0 1; do i=$b; while [ $i -lt 4800 ]; do dd if=/dev/zero of=/mnt/old bs=8k count=1 seek=$i conv=notrunc > /dev/null 2>&1 || break; i=$((i + 2)); done; say "stopped at $i"; sync; done; dd if=/dev/zero of=/mnt/fill bs=512 2> /dev/null; sync; df -k /mnt | tail -1
rm /mnt/a/399 2>&1 | sed 's/^/R /'; say "files in a: $(ls /mnt/a | wc -l)"; [ -z "$S" ] || { rm -f /mnt/s0 2>&1 | sed 's/^/R /'; [ ! -e /mnt/s0 ]; say "the snapshot is gone: $?"; }; sync; um; fs -n -f; done; done
