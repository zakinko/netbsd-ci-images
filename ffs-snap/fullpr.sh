#!/bin/sh
# ubuntu で走る: fullpr.sh <kernel の名前>: 報告に載せる、写しが空きを使い切った時の命令そのもの。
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

I='newfs -I -O2 -s 64m /dev/rld2d > /dev/null; mount /dev/ld2d /mnt; dd if=/dev/zero of=/mnt/old bs=64k count=600 2> /dev/null; dd if=/dev/zero of=/mnt/big bs=64k count=32 2> /dev/null; sync; fssconfig -c fss0 /mnt /mnt/s0; fssconfig -u fss0'
W='for b in 0 1; do i=$b; while [ $i -lt 4800 ]; do dd if=/dev/zero of=/mnt/old bs=8k count=1 seek=$i conv=notrunc 2> /dev/null; i=$((i + 2)); done; sync; done; df -k /mnt | sed "s/^/T /"; ex() { "$@" > /var/shm/o 2>&1; echo "T $* exit $? $(head -1 /var/shm/o)"; }'
for r in 1 2; do
	echo "#### $V rm of the snapshot ($r)"; new; boot 200 "$P $I; $W; ex rm -f /mnt/s0; df -k /mnt | sed 's/^/T /'; um; fs -n -f"
	echo "#### $V rm of a file ($r)"; new; boot 200 "$P $I; echo x > /mnt/z; rm /mnt/z; touch /mnt/big; sync; $W; ex rm /mnt/big; ls /mnt | sed 's/^/T /'; um; fs -n -f"
	echo "#### $V append to a file ($r)"; new; boot 200 "$P $I; touch /mnt/big; sync; $W; ex dd if=/dev/urandom of=/mnt/big bs=64k seek=32 count=4 conv=notrunc; sync; um; mt; ls -ls /mnt/big | sed 's/^/T /'; ex cmp /mnt/big /dev/zero; um; fs -n -f"
done
