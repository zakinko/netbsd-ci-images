#!/bin/sh
# ubuntu で走る: stale.sh <kernel の名前>: link の無い snapshot を閉じた後、その block に書いた file が、電源断の後の replay で変わらないか。
# disk は、関係の無い inode の block 一つの書き込みにだけ 40 秒かかる。その間 log の古い記録は消えない。
V=$1; . ffs-snap/common.sh
for k in snap snap snap snap snap snap none none none; do
	echo "#### $V $k"; new 256m; B=; [ $k = none ] && B='dd if=/dev/zero of=/mnt/old bs=64k count=60 2> /dev/null;'
	boot 300 "$P newfs -I -O2 -s 256m /dev/rld2d > /dev/null; tunefs -l 8m /dev/rld2d > /dev/null 2>&1; mt -o log; um; dumpfs -s /dev/rld2d | grep loc | sed 's/^/T /'; mt -o async; i=0; while [ \$i -lt 40 ]; do put d\$i 100; i=\$((i + 1)); done; $B : > /mnt/d30/F; sync; dd if=/dev/zero of=/mnt/fill bs=64k count=3500 2> /dev/null; sync; ls -di /mnt /mnt/d30 /mnt/d30/F /mnt/d[0-4]/0 /mnt/old 2> /dev/null | sed 's/^ */T inode /'; echo T free \$(df -k /mnt | tail -1); um"
	r=$(python3 ffs-snap/inoblk.py d.img l); echo "held: $r"; rm -f nbd.s; python3 ffs-snap/nbdhold.py d.img nbd.s $r 40 > nbd.o 2>&1 & sleep 1
	[ $k = none ] && { A=:; B='rm /mnt/old'; } || { A='fssconfig -c -x fss0 /mnt /mnt/su; echo T unlinked snapshot exit $?'; B='fssconfig -u fss0'; }
	DISK='nbd+unix:///?socket=nbd.s'; boot 200 "$P mt -o log; $A; sync; sync; sleep 1; i=0; while [ \$i -lt 5 ]; do touch /mnt/d\$i/*; i=\$((i + 1)); done; sync; sleep 0.5; echo T release; date +%s; $B; date +%s; echo T write; tr '\\0' U < /dev/zero | dd of=/mnt/d30/F bs=8k 2> /dev/null; date +%s; sync; sync; sleep 3; echo T written; date +%s; echo KILLME; sleep 30"
	DISK=; grep -aE '^[0-9]{10}$' l | tr '\n' ' '; echo; sleep 1; cat nbd.o; cp --sparse=always d.img before.img
	boot 200 "$P mt -o log; ls -ls /mnt/d30/F | sed 's/^/T /'; echo T bytes changed in the file \$(tr -d U < /mnt/d30/F | wc -c); um; fs -n -f"
	python3 ffs-snap/changed.py before.img d.img
done
exit 0
