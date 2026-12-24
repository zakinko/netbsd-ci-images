#!/bin/sh
# ubuntu で走る: min.sh <kernel の名前>: snapshot と log の一番小さい再現と、対照と、重い負荷。
V=$1; sh ffs-interop/root.sh $V; sudo cp ffs-snap/rc-cmd root/etc/rc; echo $V | sudo tee root/testver > /dev/null
truncate -s 1500m root.raw; sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F root.raw; sudo chmod 666 root.raw; sudo rm -rf root
boot() {	# 秒 命令。KILLME が出たらすぐ電源を切る
	echo "$2" > cmd; truncate -s 64k cmd; rm -f l
	qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 4 -m 1024 -kernel in/$V/netbsd -append "console=com root=ld0d rw" \
	    -drive if=none,id=k0,format=raw,file=root.raw,snapshot=on -device virtio-blk-pci,drive=k0 \
	    -drive if=none,id=k1,format=raw,file=cmd -device virtio-blk-pci,drive=k1 \
	    -drive if=none,id=k2,format=raw,file=d.img -device virtio-blk-pci,drive=k2 \
	    -display none -serial file:l -monitor none -no-reboot & q=$!; n=0
	while kill -0 $q 2> /dev/null && [ $n -lt $(($1 * 10)) ]; do grep -aq KILLME l 2> /dev/null && break; sleep 0.1; n=$((n + 1)); done
	[ $n -lt $(($1 * 10)) ] || echo "$V   TIMEOUT"
	kill -9 $q 2> /dev/null; wait $q 2> /dev/null; tr -d '\r' < l > l.t; mv l.t l
	grep -aE '^T |panic|KASSERT|fault' l | grep -v KILLME | cut -c1-400 | sed "s/^/$V   /"
	grep -aA14 -m1 'panic' l | python3 ffs-snap/sym.py in/$V/netbsd | head -14 | sed "s/^/$V   /"
}
new() { rm -f d.img; truncate -s 512m d.img; }
P='sysctl -qw ddb.onpanic=0; (cd /dev; sh MAKEDEV fss) > /dev/null 2>&1; fc() { fssconfig -c $1 /mnt $2 > /var/shm/o 2>&1; echo "T snapshot exit $? $(head -1 /var/shm/o)"; fssconfig -u $1; }
'
after() {
	cp --sparse=always d.img e.img; boot 60 "$P fs -y -f > /var/shm/x; head -c 300 /var/shm/x; echo"
	cp --sparse=always e.img d.img; boot 60 "$P mt -o log && { rm -f /mnt/s*; rm -rf /mnt/old /mnt/d; um; fs -n -f; }"
}
B='newfs -I -O2 -s 64m /dev/rld2d > /dev/null; mt -o log; dd if=/dev/zero of=/mnt/old bs=64k count=64 2> /dev/null; sync; sync; sleep 1;'
for r in 1 2 3; do
	while read name cmd; do
		echo "#### $V $r $name: $cmd"; new; boot 100 "$P $B $cmd"; after
	done <<-'X'
	rm fc fss0 /mnt/s; sync; sync; sleep 1; rm /mnt/old; echo KILLME; sleep 50
	mkdir fc fss0 /mnt/s; sync; sync; sleep 1; mkdir /mnt/d; echo KILLME; sleep 50
	overwrite fc fss0 /mnt/s; sync; sync; sleep 1; dd if=/dev/zero of=/mnt/old bs=64k count=16 conv=notrunc 2> /dev/null; echo KILLME; sleep 50
	created fc fss0 /mnt/s; echo KILLME; sleep 50
	removed fc fss0 /mnt/s; sync; sync; sleep 1; rm -f /mnt/s; echo KILLME; sleep 50
	rm-sync fc fss0 /mnt/s; sync; sync; sleep 1; rm /mnt/old; sync; sync; sleep 1; echo KILLME; sleep 50
	rm-umount fc fss0 /mnt/s; sync; sync; sleep 1; rm /mnt/old; um
	nosnap sync; rm /mnt/old; echo KILLME; sleep 50
	X
done
# 重い負荷: 小さい log、三つの snapshot、四つの仕事。終わり方は umount か電源断
S='newfs -I -O2 -s 400m /dev/rld2d > /dev/null; tunefs -l 2m /dev/rld2d > /dev/null 2>&1; mt -o log
w() { i=0; while [ ! -e /var/shm/stop ]; do i=$((i + 1)); mkdir -p /mnt/w$1; dd if=/dev/zero of=/mnt/w$1/a$((i % 7)) bs=64k count=$((i * 13 % 90 + 1)) 2> /dev/null; dd if=/dev/zero of=/mnt/w$1/big bs=16k count=20 seek=$((i * 97 % 1500)) conv=notrunc 2> /dev/null; rm -f /mnt/w$1/a$(((i + 3) % 7)); put w$1/p$((i % 3)) 40; [ $((i % 5)) != 0 ] || rm -rf /mnt/w$1/p$((i % 3)); done; echo "T worker $1 loops $i"; }
for k in 1 2 3 4; do w $k & done; n=0
while [ $n -lt LOOPS ]; do for s in 0 1 2; do sleep 2; rm -f /mnt/s$s; fc fss$s /mnt/s$s > /dev/null; done; n=$((n + 1)); done; sleep 1; ls /mnt | tr "\n" " "; '
for r in 1 2 3 4; do
	echo "#### $V stress $r"; new
	[ $((r % 2)) = 0 ] && E='echo KILLME; sleep 50' || E='touch /var/shm/stop; wait; df -k /mnt | tail -1; um'
	boot 500 "$P $(echo "$S" | sed "s/LOOPS/$((10 + r))/") $E"
	cp --sparse=always d.img e.img; boot 200 'fs -y -f'; cp --sparse=always e.img d.img; boot 200 "$P mt -o log && { rm -f /mnt/s?; rm -rf /mnt/w?; um; fs -n -f; }"
done
