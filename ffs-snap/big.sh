#!/bin/sh
# ubuntu で走る: big.sh <kernel の名前>: snapshot の在る広い fs で、散らばった block を書き換えて一度に sync し、transaction が log に入るかを見る。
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
new() { rm -f d.img; truncate -s 4200m d.img; }
P='sysctl -qw ddb.onpanic=0; (cd /dev; sh MAKEDEV fss) > /dev/null 2>&1; fc() { fssconfig -c $1 /mnt $2 > /var/shm/o 2>&1; echo "T snapshot exit $? $(head -1 /var/shm/o)"; fssconfig -u $1; }
'

for bs in 16384 8192; do for k in 1 2 3 4; do
	echo "#### $V block $bs, $k snapshots, one block in every 16 or 32 MB"; new
	boot 600 "$P newfs -I -O2 -b $bs -f $((bs / 8)) -s 4000m /dev/rld2d > /dev/null; mt -o log; dd if=/dev/zero of=/mnt/old bs=1m count=3500 2> /dev/null; sync; sync; i=0; while [ \$i -lt $k ]; do fc fss\$i /mnt/s\$i; i=\$((i + 1)); done; sync; sync; sysctl -w vfs.wapbl.verbose_commit=1 > /dev/null; dumpfs -s /dev/rld2d 2> /dev/null | grep -i journal | sed 's/^/T /'
for r in 1 2 3; do i=0; while [ \$i -lt $((3500 * 1048576 / (bs * bs / 8))) ]; do dd if=/dev/zero of=/mnt/old bs=$bs count=1 seek=\$((i * $((bs / 8)) + r * 7)) conv=notrunc 2> /dev/null; i=\$((i + 1)); done; echo T round \$r; sync; sync; done; sysctl -w vfs.wapbl.verbose_commit=0 > /dev/null; um; fs -n -f"
	echo "largest transactions:" $(grep -a 'this transaction' l | sed 's/.*= //; s/ .*//' | sort -rn | head -3)
done; done
