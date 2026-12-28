# lastblk.cmd: a file is overwritten block by block with two snapshots until the space is used up. U: 1 2, L: log nolog, CC: two writers
w() { i=$1; while [ $i -lt 2048 ]; do dd if=/dev/zero of=/mnt/old bs=8k count=1 seek=$i conv=notrunc > /dev/null 2>&1 || break; i=$((i + 2)); [ $((i % 200)) -gt 1 ] || echo $i; done; say "writer $1 stopped at $i"; }
for u in ${U:-1 2}; do for l in ${L:-nolog log}; do say "==== UFS$u $l"; nf -O$u -s 64m; mt -o $l; dd if=/dev/zero of=/mnt/old bs=64k count=256 2> /dev/null; dd if=/dev/zero of=/mnt/fill bs=64k count=330 2> /dev/null; sync
fc fss0 /mnt/s0; fc fss1 /mnt/s1; if [ -n "$CC" ]; then w 0 & w 1 & wait; sync; else for b in 0 1; do w $b; sync; done; fi
df -k /mnt | tail -1; rm /mnt/fill; rm -f /mnt/s0 /mnt/s1; say "rm of the snapshots exit $?"; um; fs -n -f; done; done
