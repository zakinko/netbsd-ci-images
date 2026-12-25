#!/bin/sh
# ubuntu で走る: fragdirs.sh <kernel の名前>: snapshot がいくつか在る fs で、cylinder group に散らばった小さい directory をまとめて消す。inode と cylinder group の block は、先に触って写しておく。directory の fragment は、どの snapshot にも写される。
V=$1; . ffs-snap/common.sh
for k in 1 8 16; do for n in 200 400; do
	S="i=0; while [ \$i -lt $k ]; do fc fss0 /mnt/s\$i; i=\$((i + 1)); done"; U=:
	[ $k != u ] || { S='fssconfig -c -x fss0 /mnt /mnt/su; echo T unlinked snapshot exit $?'; U='fssconfig -u fss0'; }
	echo "#### $V $k snapshots, rmdir of $n small directories"; new 1500m
	boot 600 "$P newfs -I -O2 -b 4096 -f 512 -s 1500m /dev/rld2d > /dev/null; mt -o async; i=0; while [ \$i -lt $n ]; do echo /mnt/D\$i; i=\$((i + 1)); done > /var/shm/n; xargs mkdir < /var/shm/n; sync; um; mt -o log; dumpfs -s /dev/rld2d 2> /dev/null | grep -i '^ncg\|loc1' | sed 's/^/T /'
$S; sync; sync; sleep 1; xargs touch < /var/shm/n; dd if=/dev/zero of=/mnt/all bs=64k count=13000 2> /dev/null; sync; rm /mnt/all; sync; sync; echo T prepared \$(df -k /mnt | tail -1); verb 1; xargs rmdir < /var/shm/n; echo T rmdir exit \$?; sync; sync; verb 0; echo T alive; $U; rm -f /mnt/s?; um; fs -n -f"; big
done; done
exit 0
