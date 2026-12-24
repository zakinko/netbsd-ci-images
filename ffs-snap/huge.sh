#!/bin/sh
# ubuntu で走る: huge.sh <kernel の名前>: 一回の write(2) が大きい時に transaction が log に入るか。snapshot 無しの新しい file と、snapshot 有りの上書き。
V=$1; sh ffs-interop/root.sh $V; sudo cp ffs-snap/rc-cmd root/etc/rc; echo $V | sudo tee root/testver > /dev/null
truncate -s 1500m root.raw; sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F root.raw; sudo chmod 666 root.raw; sudo rm -rf root
boot() {	# 秒 命令。KILLME が出たらすぐ電源を切る
	echo "$2" > cmd; truncate -s 64k cmd; rm -f l
	qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 4 -m 6144 -kernel in/$V/netbsd -append "console=com root=ld0d rw" \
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
new() { rm -f d.img; truncate -s 4000m d.img; }
P='sysctl -qw ddb.onpanic=0; (cd /dev; sh MAKEDEV fss) > /dev/null 2>&1; fc() { fssconfig -c $1 /mnt $2 > /var/shm/o 2>&1; echo "T snapshot exit $? $(head -1 /var/shm/o)"; fssconfig -u $1; }
'

for t in 'no snapshot, new file' '1 snapshot, overwrite'; do for w in 400m 1400m; do for l in 1m 0; do
	case $t in no*) A=; S=;; *) A="dd if=/dev/zero of=/mnt/f bs=1m count=1400 2> /dev/null; sync; sync;" S="fc fss0 /mnt/s0; sync; sync;";; esac
	echo "#### $V $t, one write of $w, log $l"; new
	boot 400 "$P newfs -I -O2 -b 8192 -f 1024 /dev/rld2d > /dev/null; [ $l = 0 ] || tunefs -l $l /dev/rld2d > /dev/null 2>&1; mt -o log; $A $S sysctl -w vfs.wapbl.verbose_commit=1 > /dev/null; ulimit -d unlimited; dd if=/dev/zero of=/mnt/f bs=$w count=1 conv=notrunc 2>&1 | tail -1 | sed 's/^/T dd /'; sync; sync; sysctl -w vfs.wapbl.verbose_commit=0 > /dev/null; um; fs -n -f"
	echo "largest transactions:" $(grep -a 'this transaction' l | sed 's/.*= //; s/ .*//' | sort -rn | head -3)
done; done; done
