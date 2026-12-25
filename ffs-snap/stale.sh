#!/bin/sh
# ubuntu で走る: stale.sh <kernel の名前>: link の無い snapshot を閉じた後、その block に書いて fsync した file が、電源断の後の replay で変わらないか。
V=$1; . ffs-snap/common.sh
for k in snap none; do for d in 0 0.05 0.2 0.5 1 2; do
	echo "#### $V $k, power off $d s after the fsync"; new 256m
	IOPS= boot 300 "$P newfs -I -O2 -s 256m /dev/rld2d > /dev/null; mt -o async; i=0; while [ \$i -lt 40 ]; do put d\$i 100; i=\$((i + 1)); done; sync; dd if=/dev/zero of=/mnt/fill bs=64k count=3500 2> /dev/null; sync; echo T free \$(df -k /mnt | tail -1); um" > o.fill; tail -2 o.fill
	[ $k = none ] && { A=:; B='rm /mnt/fill0'; A='dd if=/dev/zero of=/mnt/fill0 bs=64k count=40 2> /dev/null; sync'; } || { A='fssconfig -c -x fss0 /mnt /mnt/su; echo T unlinked snapshot exit $?'; B='fssconfig -u fss0'; }
	IOPS=300 boot 300 "$P mt -o log; $A; i=0; while [ \$i -lt 40 ]; do touch /mnt/d\$i/*; i=\$((i + 1)); done; $B; tr '\\0' U < /dev/zero | dd of=/mnt/F bs=8k 2> /dev/null & 
i=0; sleep 0.2; while [ \$i -lt 40 ]; do touch /mnt/d\$i/*; i=\$((i + 1)); done & wait; fsync /mnt/F; echo T fsync exit \$?; sleep $d; echo KILLME; sleep 30"
	IOPS= boot 200 "$P mt -o log; ls -ls /mnt/F | sed 's/^/T /'; echo T bytes changed in the file \$(tr -d U < /mnt/F | wc -c); um; fs -n -f"
done; done
exit 0
