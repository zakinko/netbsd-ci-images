# full.cmd: a snapshot has used up the space, then a file with indirect blocks and the snapshot are removed. U: 1 2, L: log nolog, C: the
# directory and the inode have been copied before
for u in ${U:-1 2}; do for l in ${L:-nolog log}; do say "==== UFS$u $l"; nf -O$u -s 64m; mt -o $l; dd if=/dev/zero of=/mnt/old bs=64k count=600 2> /dev/null; dd if=/dev/zero of=/mnt/big bs=64k count=32 2> /dev/null; sync; fc fss0 /mnt/s0
[ -z "$C" ] || { echo x > /mnt/z; rm /mnt/z; touch /mnt/big; sync; }
for b in 0 1; do i=$b; while [ $i -lt 4800 ]; do dd if=/dev/zero of=/mnt/old bs=8k count=1 seek=$i conv=notrunc > /dev/null 2>&1 || break; i=$((i + 2)); [ $((i % 400)) -gt 1 ] || echo $i; done; say "stopped at $i"; sync; done; df -k /mnt | tail -1
[ -z "$C" ] || { rm /mnt/big; say "rm of the file exit $?"; sync; }
rm -f /mnt/s0 2>&1 | sed 's/^/R /'; [ ! -e /mnt/s0 ]; say "the snapshot is gone: $?"; sync; df -k /mnt | tail -1; um; fs -n -f; done; done
