#!/bin/sh
# ubuntu で走る: oldsnap.sh <kernel の名前>: 最後の block の直しの無い kernel (同じ artifact の cow) で作った snapshot を、直した kernel で使うとどうなるか。対照は同じ kernel で作った物。
V=$1; sh ffs-interop/root.sh $V; sudo cp ffs-snap/rc-cmd root/etc/rc; echo $V | sudo tee root/testver > /dev/null
truncate -s 1500m root.raw; sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F root.raw; sudo chmod 666 root.raw; sudo rm -rf root
boot() {	# 秒 命令 kernel。KILLME が出たらすぐ電源を切る
	echo "$2" > cmd; truncate -s 64k cmd; rm -f l
	qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 4 -m 1024 -kernel in/${3:-$V}/netbsd -append "console=com root=ld0d rw" \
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

for o in 1 2; do for K in cow $V; do
	echo "#### $V UFS$o: snapshots made by $K"; new
	boot 100 "$P newfs -I -O$o -s 64m /dev/rld2d > /dev/null; mt; dd if=/dev/zero of=/mnt/old bs=64k count=256 2> /dev/null; dd if=/dev/zero of=/mnt/fill bs=64k count=330 2> /dev/null; sync; fc fss0 /mnt/s0; fc fss1 /mnt/s1; um; fs -n -f" $K
	boot 200 "$P mt; for b in 0 1; do i=\$b; while [ \$i -lt 2048 ]; do dd if=/dev/zero of=/mnt/old bs=8k count=1 seek=\$i conv=notrunc 2> /dev/null; i=\$((i + 2)); done; sync; done; df -k /mnt | sed 's/^/T /'; um; fs -n -f"
done; done
