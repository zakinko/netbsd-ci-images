#!/bin/sh
# ubuntu で走る: list.sh <kernel の名前>: snapshot を作った直後か消した直後に電源を切り、superblock の一覧と file がずれるか、その後どうなるかを見る。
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

F='look() { fssconfig fss0 /mnt $1 2>&1 | sed "s/^/T /"; mkdir -p /snap; mount -t ffs -r /dev/fss0 /snap 2>&1 | sed "s/^/T /"; echo "T old in the snapshot: $(cksum < /snap/old)"; umount /snap; fssconfig -u fss0; }
'
D="dmesg | grep ffs_snapshot | sed 's/^/T dmesg /';"
I="newfs -I -O2 -s 64m /dev/rld2d > /dev/null; mt -o log; dd if=/dev/urandom of=/mnt/old bs=64k count=100 2> /dev/null; echo x > /mnt/f; sync; sync;"
for r in 1 2 3; do
	echo "#### $V remove a snapshot, fsync another file, power off ($r)"; new
	boot 100 "$P $F $I fc fss0 /mnt/s0; sync; sync; sleep 1; rm -f /mnt/s0; sqlite3 /mnt/t.db 'create table a(b)' 2>&1 | sed 's/^/T /'; echo T fsync done; echo KILLME; sleep 50"
	boot 100 "$P $F mt -o log; $D ls /mnt | tr '\\n' ' ' | sed 's/^/T /'; echo; fc fss0 /mnt/s1; um; mt -o log; look /mnt/s1; um; fs -n -f"
	echo "#### $V make a snapshot, fsync another file, power off, overwrite ($r)"; new
	boot 100 "$P $F $I echo T old: \$(cksum < /mnt/old); fc fss0 /mnt/s0; sqlite3 /mnt/t.db 'create table a(b)' 2>&1 | sed 's/^/T /'; echo T fsync done; echo KILLME; sleep 50"
	boot 100 "$P $F mt -o log; $D ls /mnt | tr '\\n' ' ' | sed 's/^/T /'; echo; look /mnt/s0; dd if=/dev/zero of=/mnt/old bs=8k count=1 seek=50 conv=notrunc 2> /dev/null; sync; um; mt -o log; look /mnt/s0; um; fs -n -f"
done
