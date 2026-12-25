#!/bin/sh
# ubuntu で走る: reuse.sh <kernel の名前>: snapshot を消した後の block に書いた file が、電源断の後の replay で壊れないか (-o log)。
V=$1; sh ffs-interop/root.sh $V; sudo cp ffs-snap/rc-cmd root/etc/rc; echo $V | sudo tee root/testver > /dev/null
truncate -s 1500m root.raw; sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F root.raw; sudo chmod 666 root.raw; sudo rm -rf root
boot() {	# 秒 命令。KILLME が出たらすぐ電源を切る
	echo "$2" > cmd; truncate -s 64k cmd; rm -f l
	qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 2 -m 1024 -kernel in/$V/netbsd -append "console=com root=ld0d rw" \
	    -drive if=none,id=k0,format=raw,file=root.raw,snapshot=on -device virtio-blk-pci,drive=k0 \
	    -drive if=none,id=k1,format=raw,file=cmd -device virtio-blk-pci,drive=k1 \
	    -drive if=none,id=k2,format=raw,file=d.img -device virtio-blk-pci,drive=k2 \
	    -display none -serial file:l -monitor none -no-reboot & q=$!; n=0
	while kill -0 $q 2> /dev/null && [ $n -lt $(($1 * 20)) ]; do grep -aq KILLME l 2> /dev/null && break; sleep 0.05; n=$((n + 1)); done
	[ $n -lt $(($1 * 20)) ] || echo "$V   TIMEOUT"
	kill -9 $q 2> /dev/null; wait $q 2> /dev/null; tr -d '\r' < l > l.t; mv l.t l
	grep -aE '^T |panic|KASSERT' l | grep -v KILLME | cut -c1-300 | sed "s/^/$V   /"
}
P='sysctl -qw ddb.onpanic=0; (cd /dev; sh MAKEDEV fss) > /dev/null 2>&1'
for O in 1 2; do for k in none snap snap snap snap2; do
	case $k in
	none)	A='dd if=/dev/zero of=/mnt/s bs=64k count=20 2> /dev/null; sync';;
	*)	A='fssconfig -c fss0 /mnt /mnt/s; echo T snapshot exit $?; fssconfig -u fss0';;
	esac
	W='rm -f /mnt/s; tr "\0" U < /dev/zero | dd of=/mnt/f bs=64k conv=fsync 2> /dev/null; ls -ls /mnt/f | sed "s/^/T /"'
	C='echo "T bytes changed by the replay in the file $(tr -d U < /mnt/f | wc -c)"'
	if [ $k = snap2 ]; then
		W='rm -f /mnt/s; fssconfig -c fss1 /mnt /mnt/t; echo T second snapshot exit $?; dd if=/dev/rfss1 bs=64k 2> /dev/null | md5 | sed "s/^/T snapshot /"'
		C='fssconfig fss1 /mnt /mnt/t; echo T snapshot active exit $?; dd if=/dev/rfss1 bs=64k 2> /dev/null | md5 | sed "s/^/T snapshot /"; fsck_ffs -n -f /dev/rfss1 | tail -3 | sed "s/^/T snapshot fsck /"; fssconfig -u fss1'
	fi
	echo "#### $V UFS$O $k"; rm -f d.img; truncate -s 64m d.img
	boot 200 "$P; newfs -I -O$O -s 64m /dev/rld2d > /dev/null; mt -o log; mkdir /mnt/a; put a 100; sync; sync; sleep 1; $A; $W; echo KILLME; sleep 30"
	boot 200 "$P; mt -o log; $C; um; fs -n -f"
done; done
exit 0
