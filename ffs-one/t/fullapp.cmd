# fullapp.cmd: N blocks are free, and a file with an indirect block that a snapshot still needs gets a new block: what does dd say, and is the data
# there? The directory and the inodes have been copied before. U: 1 2, L: log nolog, SY: more arguments for dd
i=0; while [ $i -lt 1024 ]; do echo abcdefg; i=$((i + 1)); done > pat
for u in ${U:-1 2}; do for l in ${L:-nolog log}; do for N in 1 2 3; do say "==== UFS$u $l, $N blocks free"; nf -O$u -s 64m; mt -o $l; dd if=/dev/zero of=/mnt/big bs=64k count=32 2> /dev/null; sync; fc fss0 /mnt/s0; touch /mnt/big
k=0; while [ $k -lt $N ]; do k=$((k + 1)); dd if=/dev/zero of=/mnt/r$k bs=8k count=1 2> /dev/null; done; : > /mnt/fill; : > /mnt/fill2; sync; sync; sleep 1; dd if=/dev/zero of=/mnt/fill bs=8k 2> /dev/null; dd if=/dev/zero of=/mnt/fill2 bs=512 2> /dev/null; sync; rm /mnt/r?; sync; sync; sleep 1; df -k /mnt | tail -1
dd $SY if=pat of=/mnt/big bs=8k count=1 seek=256 conv=notrunc 2> $O; say "dd exit $? $(grep -v records $O | tr '\n' ' ')"; say "size $(ls -l /mnt/big | awk '{print $5}')"; um; mt -o $l; if dd if=/mnt/big bs=8k count=1 skip=256 2> /dev/null | cmp -s - pat; then say "the data is there"; else say "the data is not there, size $(ls -l /mnt/big | awk '{print $5}')"; fi
mkdir /mnt/d1 /mnt/d2 > $O 2>&1; say "mkdir exit $? $(head -1 $O)"; um; fs -n -f; done; done; done
