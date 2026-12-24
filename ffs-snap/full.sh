#!/bin/sh
# ubuntu で走る: full.sh <kernel の名前>: 二つの snapshot のある fs で、copy が fs の最後の block まで使う時。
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
for o in 1 2; do for L in '' '-o log'; do
	echo "#### $V UFS$o ${L:-nolog} contents of the snapshot after an overwrite"; new
	boot 200 "$P newfs -I -O$o -s 256m /dev/rld2d > /dev/null; mt $L; dd if=/dev/urandom of=/mnt/old bs=64k count=256 2> /dev/null; sync; sync; md5 -q /mnt/old | sed 's/^/T before /'; mkdir -p /s
fc fss0 /mnt/s0; fssconfig -c fss0 /mnt /mnt/s0; mount -t ffs -r /dev/fss0 /s; md5 -q /s/old | sed 's/^/T snapshot /'; umount /s
dd if=/dev/zero of=/mnt/old bs=64k count=256 conv=notrunc 2> /dev/null; sync; sync; sleep 2; du -k /mnt/s0 | sed 's/^/T copied /'
mount -t ffs -r /dev/fss0 /s; md5 -q /s/old | sed 's/^/T snapshot after the overwrite /'; cmp -l /s/old /mnt/old | wc -l | sed 's/^/T bytes that differ from the new data /'; umount /s; fssconfig -u fss0; rm -f /mnt/s0; um; fs -n -f"
	echo "#### $V UFS$o ${L:-nolog} the same, read after a new mount"; new
	boot 200 "$P newfs -I -O$o -s 256m /dev/rld2d > /dev/null; mt $L; dd if=/dev/urandom of=/mnt/old bs=64k count=256 2> /dev/null; sync; sync; cp /mnt/old /var/shm/old; mkdir -p /s
fc fss0 /mnt/s0; dd if=/dev/zero of=/mnt/old bs=64k count=256 conv=notrunc 2> /dev/null; sync; sync; du -k /mnt/s0 | sed 's/^/T copied /'
umount /mnt; mt $L; fssconfig fss0 /mnt /mnt/s0 || echo T fssconfig failed; mount -t ffs -r /dev/fss0 /s; cmp /var/shm/old /s/old > /dev/null; echo T cmp of the old data and the snapshot exit \$?
for i in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do dd if=/var/shm/old of=/var/shm/a bs=8k count=1 skip=\$i 2> /dev/null; dd if=/s/old of=/var/shm/b bs=8k count=1 skip=\$i 2> /dev/null; cmp -s /var/shm/a /var/shm/b && echo old || echo new; done > /var/shm/r; echo T first 16 blocks in the snapshot: \$(cat /var/shm/r)
umount /s; fssconfig -u fss0; rm -f /mnt/s0; um; fs -n -f"
	echo "#### $V UFS$o ${L:-nolog} two snapshots, block by block until the disk is full"; new
	boot 400 "$P newfs -I -O$o -s 64m /dev/rld2d > /dev/null; mt $L; dd if=/dev/zero of=/mnt/old bs=64k count=256 2> /dev/null; dd if=/dev/zero of=/mnt/fill bs=64k count=330 2> /dev/null; sync; sync; sleep 1
fc fss0 /mnt/s0; fc fss1 /mnt/s1; sync; sync; echo T \$(df -k /mnt | tail -1)
for b in 0 1; do i=\$b; while [ \$i -lt 2048 ]; do dd if=/dev/zero of=/mnt/old bs=8k count=1 seek=\$i conv=notrunc 2> /dev/null; i=\$((i + 2)); done; sync; sync; echo T \$(df -k /mnt | tail -1); done
rm -f /mnt/s? /mnt/old; um; fs -n -f"
done; done
