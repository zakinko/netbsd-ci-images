#!/bin/sh
# ubuntu で走る: dealloc.sh <kernel の名前>: block が散らばった空の directory を消す。登録した解放が、log に書き出す時に snapshot の間接 block を変える。
V=$1; . ffs-snap/common.sh
for b in 4096 8192; do for k in 1 2 4; do
	echo "#### $V $b byte blocks, $k snapshots, rmdir of a scattered directory"; new 1024m
	boot 900 "$P newfs -I -O2 -b $b -f $b -m 0 -i 32768 -s 1024m /dev/rld2d > /dev/null; mt -o async; mkdir /mnt/a; put a 6000; sync
$(scatter $b $((b == 4096 ? 500 : 1010)))
mkdir /mnt/D; n=\$(printf '%0230d' 0); i=0; while [ \$i -lt $((b == 4096 ? 2700 : 4200)) ]; do echo /mnt/D/\$n\$i; i=\$((i + 1)); done > /var/shm/n; xargs -n 50 touch < /var/shm/n; sync; ls -lsd /mnt/D | sed 's/^/T /'; xargs -n 50 rm < /var/shm/n; ls -lsd /mnt/D | sed 's/^/T /'; i=0; while [ \$i -lt 80 ]; do rm /mnt/f/\$((i + 3)); i=\$((i + 1)); done; sync; um; mt -o log
i=0; while [ \$i -lt $k ]; do fc fss0 /mnt/s\$i; i=\$((i + 1)); done; sync; sync; sleep 1; verb 1; i=0; touch /mnt/a/*; rmdir /mnt/D; echo T rmdir exit \$?; sync; sync; verb 0; echo T alive; rm -f /mnt/s?; um; fs -n -f"; big
done; done
exit 0
