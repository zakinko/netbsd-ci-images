#!/bin/sh
# ubuntu で走る: reuse.sh <kernel の名前>: snapshot を消した後の block に書いた file が、電源断の後の replay で壊れないか (-o log)。
V=$1; sh ffs-interop/root.sh $V; sudo cp ffs-snap/rc-cmd root/etc/rc; echo $V | sudo tee root/testver > /dev/null
truncate -s 1500m root.raw; sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F root.raw; sudo chmod 666 root.raw; sudo rm -rf root
boot() {	# 秒 命令。KILLME が出たらすぐ電源を切る
	printf '%s\n' "$2" > cmd; truncate -s 64k cmd; rm -f l
	qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 2 -m 1024 -kernel in/$V/netbsd -append "console=com root=ld0d rw" \
	    -drive if=none,id=k0,format=raw,file=root.raw,snapshot=on -device virtio-blk-pci,drive=k0 \
	    -drive if=none,id=k1,format=raw,file=cmd -device virtio-blk-pci,drive=k1 \
	    -drive if=none,id=k2,format=raw,file=d.img,throttling.iops-total=${IOPS:-1000000} -device virtio-blk-pci,drive=k2 \
	    -display none -serial file:l -monitor none -no-reboot & q=$!; n=0
	while kill -0 $q 2> /dev/null && [ $n -lt $(($1 * 20)) ]; do grep -aq KILLME l 2> /dev/null && break; sleep 0.05; n=$((n + 1)); done
	[ $n -lt $(($1 * 20)) ] || echo "$V   TIMEOUT"
	kill -9 $q 2> /dev/null; wait $q 2> /dev/null; tr -d '\r' < l > l.t; mv l.t l
	grep -aE '^T |panic|KASSERT' l | grep -v KILLME | cut -c1-300 | sed "s/^/$V   /"
}
P='sysctl -qw ddb.onpanic=0; (cd /dev; sh MAKEDEV fss) > /dev/null 2>&1'
# fs をほぼ一杯にして、snapshot の在った block にしか新しい file が入らないようにする。disk を遅くして、前の commit の書き込みが残っている間に次の commit をさせる。
for O in 1 2; do for k in none snap; do for d in 0 0.1 0.3 0.6 1 2; do
	case $k in
	none)	A='dd if=/dev/zero of=/mnt/s bs=64k count=20 2> /dev/null; sync';;
	*)	A='fssconfig -c fss0 /mnt /mnt/s; echo T snapshot exit $?; fssconfig -u fss0';;
	esac
	echo "#### $V UFS$O $k, power off after $d s"; rm -f d.img; truncate -s 64m d.img
	IOPS= boot 200 "$P; newfs -I -O$O -s 64m /dev/rld2d > /dev/null; mt -o log; mkdir /mnt/a; put a 100; dd if=/dev/zero of=/mnt/fill bs=64k count=850 2> /dev/null; sync; um" > /dev/null
	IOPS=150 boot 300 "$P; mt -o log; $A; rm -f /mnt/s; tr '\\0' U < /dev/zero | dd of=/mnt/f bs=8k 2> /dev/null; sync; sleep $d; echo KILLME; sleep 30"
	IOPS= boot 200 "$P; mt -o log; ls -ls /mnt/f /mnt/s 2>&1 | sed 's/^/T /'; echo T bytes changed in the file \$(tr -d U < /mnt/f | wc -c); um; fs -n -f"
done; done; done
exit 0
