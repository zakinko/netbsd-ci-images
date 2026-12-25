#!/bin/sh
# ubuntu で走る: fullscat.sh <kernel の名前>: 空きの無い fs で、散らばった file を rm した後、snapshot の中の file が元のままか。
V=$1; . ffs-snap/common.sh
for O in 1 2; do for n in 420 900; do
	echo "#### $V UFS$O a scattered file of $n blocks, no space"; new 2048m
	boot 900 "$P newfs -I -O$O -b 4096 -f 4096 -m 0 -i 32768 -s $((n * 5 / 2))m /dev/rld2d > /dev/null; tunefs -l 1m /dev/rld2d > /dev/null 2>&1; mt -o async; mkdir /mnt/d
$(scatter 4096 500)
dd if=/dev/urandom of=/mnt/d/B bs=4k count=$n 2> /dev/null; sync; ls -ls /mnt/d/B | sed 's/^/T /'; md5 < /mnt/d/B | sed 's/^/T before: /'; i=0; while [ \$i -lt 60 ]; do rm /mnt/f/\$((i + 3)); i=\$((i + 1)); done; sync; um; mt -o log; dumpfs -s /dev/rld2d 2> /dev/null | grep -i 'loc1\|loc2' | sed 's/^/T /'
fc fss0 /mnt/s0; echo y > /mnt/d/new; rm /mnt/d/new; touch /mnt/d/B; sync; sync; sleep 1; fill fill; umount /mnt; mt -o log
verb 1; rm /mnt/d/B; echo T rm exit \$?; sync; sync; verb 0; ls /mnt/d | sed 's/^/T left /'; echo T free \$(df -k /mnt | tail -1); insnap /mnt/s0 /snap/d/B; rm -f /mnt/s0; echo T rm snapshot exit \$?; um; fs -n -f"; big
done; done
exit 0
