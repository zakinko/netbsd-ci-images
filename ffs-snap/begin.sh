#!/bin/sh
# ubuntu で走る: begin.sh <kernel の名前>: 試験用の sysctl の在る kernel で、transaction を始められない時。
V=$1; sh ffs-interop/root.sh $V; sudo cp ffs-snap/rc-cmd root/etc/rc; echo $V | sudo tee root/testver > /dev/null
truncate -s 1500m root.raw; sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F root.raw; sudo chmod 666 root.raw; sudo rm -rf root
boot() {	# 秒 命令。KILLME が出たらすぐ電源を切る
	echo "$2" > cmd; truncate -s 64k cmd; rm -f l
	qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 4 -m 1024 -kernel in/$V/netbsd -append "console=com root=ld0d rw" \
	    -drive if=none,id=k0,format=raw,file=root.raw,snapshot=on -device virtio-blk-pci,drive=k0 \
	    -drive if=none,id=k1,format=raw,file=cmd -device virtio-blk-pci,drive=k1 \
	    ${D:--drive if=none,id=k2,format=raw,file=d.img} -device virtio-blk-pci,drive=k2 \
	    -display none -serial file:l -monitor none -no-reboot & q=$!; n=0
	while kill -0 $q 2> /dev/null && [ $n -lt $(($1 * 10)) ]; do grep -aq KILLME l 2> /dev/null && break; sleep 0.1; n=$((n + 1)); done
	[ $n -lt $(($1 * 10)) ] || echo "$V   TIMEOUT"
	kill -9 $q 2> /dev/null; wait $q 2> /dev/null; tr -d '\r' < l > l.t; mv l.t l
	grep -aE '^T |TEST|panic|KASSERT|fault|forced dealloc' l | grep -v KILLME | cut -c1-400 | sed "s/^/$V   /"
	grep -aA14 -m1 'panic' l | python3 ffs-snap/sym.py in/$V/netbsd | head -14 | sed "s/^/$V   /"
}
P='sysctl -qw ddb.onpanic=0; (cd /dev; sh MAKEDEV fss) > /dev/null 2>&1; fc() { fssconfig -c $1 /mnt $2 > /var/shm/o 2>&1; echo "T snapshot exit $? $(head -1 /var/shm/o)"; fssconfig -u $1; }
fill() { dd if=/dev/zero of=/mnt/$1 bs=8k > /dev/null 2>&1; dd if=/dev/zero of=/mnt/${1}2 bs=512 > /dev/null 2>&1; sync; sync; sleep 1; echo T free $(df -k /mnt | tail -1); }
'
new() { rm -f d.img; truncate -s $1 d.img; }
echo "#### $V a snapshot removed from a full file system"; new 256m
boot 200 "$P newfs -I -O2 -s 64m /dev/rld2d > /dev/null; mt -o log; mkdir /mnt/a; i=0; while [ \$i -lt 400 ]; do echo x > /mnt/a/\$i; i=\$((i + 1)); done; sync; fc fss0 /mnt/a/s0; sync; sync; sleep 1; fill fill; um"
cp --sparse=always d.img full.img
for n in 1 2 3 4 5 6 8 10 14 20; do
	echo "#### $V rm of the snapshot, begin $n fails"; cp --sparse=always full.img d.img
	boot 100 "$P mt -o log; sysctl -w vfs.wapbl.fail_begin=$n > /dev/null; rm -f /mnt/a/s0; echo T rm exit \$?; sysctl -w vfs.wapbl.fail_begin=0 > /dev/null; ls /mnt/a/s0; echo y > /mnt/a/5; rm -f /mnt/a/s0; echo T second rm exit \$?; sync; echo z > /mnt/a/6; rm -f /mnt/fill; sync; um; fs -n -f"
done
for n in 0 1; do
	echo "#### $V dirty pages at the reclaim of a vnode, putpages fails $n"; new 512m
	boot 200 "$P newfs -I -O2 -s 512m /dev/rld2d > /dev/null; mt -o log; dd if=/dev/zero of=/mnt/old bs=64k count=800 2> /dev/null; sync; fc fss0 /mnt/s0; sync; sleep 1; m=\$(sysctl -n kern.maxvnodes); dd if=/dev/urandom of=/mnt/old bs=64k count=800 conv=notrunc 2> /dev/null; sysctl -w vfs.wapbl.fail_putpages=$n > /dev/null; sysctl -w kern.maxvnodes=60 2>&1 | sed 's/^/T /'; find / -xdev -type f -size +1000000 > /dev/null; find / -xdev -type f -size +1000000 > /dev/null; sleep 3; sysctl -w kern.maxvnodes=\$m > /dev/null; sysctl vfs.wapbl.fail_putpages | sed 's/^/T /'; echo T alive; sync; um; fs -n -f"
done
exit 0
