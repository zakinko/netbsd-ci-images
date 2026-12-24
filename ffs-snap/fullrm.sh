#!/bin/sh
# ubuntu で走る: fullrm.sh <kernel の名前>: snapshot の在る fs が一杯の時に、間接 block の在る file を消す。と、広い fs での重い負荷。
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
for o in 1 2; do for L in '' '-o log'; do
	echo "#### $V UFS$o ${L:-nolog}: fill the disk with copies, then remove a file with indirect blocks"; new
	boot 300 "$P newfs -I -O$o -s 64m /dev/rld2d > /dev/null; mt $L; dd if=/dev/zero of=/mnt/old bs=64k count=600 2> /dev/null; dd if=/dev/zero of=/mnt/big bs=64k count=32 2> /dev/null; sync; sync; fc fss0 /mnt/s0; echo x > /mnt/z; rm /mnt/z; touch /mnt/big; sync; sync; for b in 0 1; do i=\$b; while [ \$i -lt 4800 ]; do dd if=/dev/zero of=/mnt/old bs=8k count=1 seek=\$i conv=notrunc 2> /dev/null; i=\$((i + 2)); done; sync; done; echo T \$(df -k /mnt | tail -1); echo T remove; rm /mnt/big 2>&1 | sed 's/^/T /'; dmesg | grep 'unlinked ino' | sed 's/^/T /'; echo T left \$(ls /mnt); um; fs -n -f"
	grep -a 'unlinked ino' l | sed "s/^/$V   /"
done; done
new; truncate -s 1800m d.img
S='newfs -I -O2 -s 1700m /dev/rld2d > /dev/null; tunefs -l 2m /dev/rld2d > /dev/null 2>&1; mt -o log
w() { i=0; while [ ! -e /var/shm/stop ]; do i=$((i + 1)); mkdir -p /mnt/w$1; dd if=/dev/zero of=/mnt/w$1/a$((i % 7)) bs=64k count=$((i * 13 % 90 + 1)) 2> /dev/null; dd if=/dev/zero of=/mnt/w$1/big bs=16k count=20 seek=$((i * 97 % 1500)) conv=notrunc 2> /dev/null; rm -f /mnt/w$1/a$(((i + 3) % 7)); put w$1/p$((i % 3)) 40; [ $((i % 5)) != 0 ] || rm -rf /mnt/w$1/p$((i % 3)); done; echo "T worker $1 loops $i"; }
for k in 1 2 3 4; do w $k & done; n=0
while [ $n -lt LOOPS ]; do for s in 0 1 2; do sleep 2; rm -f /mnt/s$s; fc fss$s /mnt/s$s > /dev/null; done; n=$((n + 1)); done; sleep 1; ls /mnt | tr "\n" " "; '
for r in 1 2 3 4; do
	echo "#### $V stress on a 1.7 GB file system $r"; rm -f d.img; truncate -s 1800m d.img
	[ $((r % 2)) = 0 ] && E='echo KILLME; sleep 50' || E='touch /var/shm/stop; wait; df -k /mnt | tail -1; um'
	boot 500 "$P $(echo "$S" | sed "s/LOOPS/$((10 + r))/") $E"; grep -aE 'unlinked ino|full' l | tail -3 | sed "s/^/$V   /"
	cp --sparse=always d.img e.img; boot 200 'fs -y -f'; cp --sparse=always e.img d.img; boot 200 "$P mt -o log && { rm -f /mnt/s?; rm -rf /mnt/w?; um; fs -n -f; }"
done
