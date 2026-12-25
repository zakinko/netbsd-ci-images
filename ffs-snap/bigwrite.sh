#!/bin/sh
# ubuntu で走る: bigwrite.sh <kernel の名前>: 一回の大きい write が途中で ENOSPC になった後、file が元の長さに戻るか。
V=$1; MEM=3000; . ffs-snap/common.sh
for k in 0 1; do for pre in 340 360 370 380 390 400 420; do
	echo "#### $V $k snapshots, one large write, $pre MB free"; new 1024m
	boot 600 "$P newfs -I -O2 -b 4096 -f 4096 -m 0 -s 1024m /dev/rld2d > /dev/null; mt -o log; dd if=/dev/zero of=/mnt/w bs=4k count=100 2> /dev/null; sync; a=\$(df -k /mnt | awk 'END { print int(\$4 / 1024) - $pre }'); dd if=/dev/zero of=/mnt/old bs=1m count=\$a 2> /dev/null; sync
[ $k = 0 ] || fc fss0 /mnt/s0; sync; sync; echo T before \$(ls -ls /mnt/w); echo T free \$(df -k /mnt | tail -1); verb 1
dd if=/dev/zero of=/mnt/w bs=1000m count=1 seek=0 oflag=append conv=notrunc > /var/shm/o 2>&1; echo T dd exit \$? \$(grep -v records /var/shm/o | head -1); verb 0
echo T after \$(ls -ls /mnt/w); echo T free \$(df -k /mnt | tail -1); sync; sync; echo T alive; rm -f /mnt/s0 /mnt/w; um; fs -n -f"; big
done; done
exit 0
