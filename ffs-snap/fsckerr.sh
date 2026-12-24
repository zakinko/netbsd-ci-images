#!/bin/sh
# ubuntu で走る: fsckerr.sh <kernel の名前>: log の残る fs を fsck_ffs が直す時、最初の n 回の書き込みが EIO になると何を言うか。
V=$1; sh ffs-interop/root.sh $V; sudo cp ffs-snap/rc-cmd root/etc/rc; echo $V | sudo tee root/testver > /dev/null
truncate -s 1500m root.raw; sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F root.raw; sudo chmod 666 root.raw; sudo rm -rf root
boot() {	# disk の引数、命令
	echo "$2" > cmd; truncate -s 64k cmd; rm -f l
	qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 2 -m 1024 -kernel in/$V/netbsd -append "console=com root=ld0d rw" \
	    -drive if=none,id=k0,format=raw,file=root.raw,snapshot=on -device virtio-blk-pci,drive=k0 \
	    -drive if=none,id=k1,format=raw,file=cmd -device virtio-blk-pci,drive=k1 $1 -device virtio-blk-pci,drive=k2 \
	    -display none -serial file:l -monitor none -no-reboot & q=$!; n=0
	while kill -0 $q 2> /dev/null && [ $n -lt 200 ]; do grep -aq KILLME l 2> /dev/null && { sleep 1; break; }; sleep 1; n=$((n + 1)); done
	kill -9 $q 2> /dev/null; wait $q 2> /dev/null; tr -d '\r' < l | grep -aE '^T |panic' | grep -v KILLME | cut -c1-600 | sed "s/^/$V   /"
}
D="-drive if=none,id=k2,format=raw,file=d.img"
truncate -s 160m d.img; boot "$D" "newfs -I -O2 /dev/rld2d > /dev/null; mt -o log; put a 300; sync; put b 300; sync; put c 200; echo KILLME; sleep 100"; cp d.img o.img
for a in -p -y; do for w in 0 1 5 all; do
	echo "#### $V fsck_ffs $a, the first $w writes fail"; cp o.img d.img; : > bd.conf
	if [ $w = all ]; then printf '[inject-error]\nevent = "none"\niotype = "write"\nerrno = "5"\n' > bd.conf
	else i=0; while [ $i -lt $w ]; do printf '[inject-error]\nevent = "none"\niotype = "write"\nerrno = "5"\nonce = "on"\n'; i=$((i + 1)); done > bd.conf; fi
	boot "-blockdev driver=file,node-name=f0,filename=d.img -blockdev driver=raw,node-name=r0,file=f0 -blockdev driver=blkdebug,node-name=k2,image=r0,config=bd.conf" "fs $a; dmesg | grep -c 'error writing' | sed 's/^/T errors /'"
	boot "$D" 'fs -n -f'
done; done
exit 0
