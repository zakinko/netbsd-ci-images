# fullnew.cmd: the space is used up by the copies for a snapshot except 4 fragments, the directory has been copied and the block with the next free
# inodes has not: new files, directories and long symbolic links are refused; then umount and fsck. U: 1 2, L: log nolog, C: chmod of a file too
P=$(printf '%0200d' 0)
for u in ${U:-1 2}; do for l in ${L:-nolog log}; do say "==== UFS$u $l"; nf -O$u -s 64m; mt -o $l; mkdir /mnt/a; i=0; while [ $i -lt 400 ]; do echo x > /mnt/a/$i; i=$((i + 1)); done; dd if=/dev/zero of=/mnt/old bs=64k count=600 2> /dev/null; sync; fc fss0 /mnt/s0; rm /mnt/a/0; dd if=/dev/zero of=/mnt/r bs=1k count=4 2> /dev/null; sync; sleep 1
for b in 0 1; do i=$b; while [ $i -lt 4800 ]; do dd if=/dev/zero of=/mnt/old bs=8k count=1 seek=$i conv=notrunc > /dev/null 2>&1 || break; i=$((i + 2)); done; say "stopped at $i"; sync; done; dd if=/dev/zero of=/mnt/fill bs=512 2> /dev/null; sync; rm /mnt/r; sync; sleep 1; df -k /mnt | tail -1
for k in 1 2 3; do (: > /mnt/a/f$k) 2> $O; say "file exit $? $(head -1 $O)"; mkdir /mnt/a/d$k 2> $O; say "mkdir exit $? $(head -1 $O)"; ln -s $P /mnt/a/l$k 2> $O; say "ln -s exit $? $(sed 's/.*: //;q' $O)"; done; sync; sleep 1; df -k /mnt | tail -1
[ -z "$C" ] || { chmod 600 /mnt/a/399 2> $O; say "chmod exit $? $(head -1 $O)"; }; say "names in a: $(ls /mnt/a | wc -l)"; um; fs -n -f; done; done
