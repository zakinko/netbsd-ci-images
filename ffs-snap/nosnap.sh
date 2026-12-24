#!/bin/sh
# ubuntu で走る: nosnap.sh <kernel の名前>: snapshot の在る fs を、options FFS_NO_SNAPSHOT の kernel (<名前>-x) で ro に mount して rw へ更新する。
V=$1; sh ffs-interop/root.sh $V; sudo cp ffs-snap/rc-cmd root/etc/rc; echo $V | sudo tee root/testver > /dev/null; cc -o sbr ffs-interop/sbraw.c
truncate -s 1500m root.raw; sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F root.raw; sudo chmod 666 root.raw; sudo rm -rf root
boot() {	# kernel、disk の引数、命令
	echo "$3" > cmd; truncate -s 64k cmd; rm -f l
	qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 2 -m 1024 -kernel in/$1/netbsd -append "console=com root=ld0d rw" \
	    -drive if=none,id=k0,format=raw,file=root.raw,snapshot=on -device virtio-blk-pci,drive=k0 \
	    -drive if=none,id=k1,format=raw,file=cmd -device virtio-blk-pci,drive=k1 $2 -device virtio-blk-pci,drive=k2 \
	    -display none -serial file:l -monitor none -no-reboot & q=$!; n=0
	while kill -0 $q 2> /dev/null && [ $n -lt 300 ]; do grep -aq KILLME l 2> /dev/null && { sleep 1; break; }; sleep 1; n=$((n + 1)); done
	kill -9 $q 2> /dev/null; wait $q 2> /dev/null; echo "$V [$1] $(echo "$3" | tr '\n' ';' | cut -c1-150)"; tr -d '\r' < l | grep -aE '^T[ #]|panic|KASSERT|fault' | grep -v KILLME | sed "s/^/$V   /"
}
sb() { echo "$V   sb $1: $(./sbr d.img)"; }
D="-drive if=none,id=k2,format=raw,file=d.img"
for o in "" "-o log"; do
	echo "#### $V: ${o:-no log}"; rm -f d.img; truncate -s 160m d.img
	boot $V "$D" "(cd /dev; sh MAKEDEV fss) > /dev/null 2>&1; newfs -I -O2 /dev/rld2d > /dev/null; mt $o; put a 300; dd if=/dev/zero of=/mnt/big bs=64k count=16 2> /dev/null; sync; fssconfig -c fss0 /mnt /mnt/s0; fssconfig -u fss0; sync; um"; sb "with a snapshot"; cksum d.img
	boot $V-x "$D" "mt -r $o; mt -u -o rw; echo T \$(mount | tail -1); mt -u -o rw; echo T \$(mount | tail -1); (dd if=/dev/urandom of=/mnt/big bs=64k count=16 conv=notrunc 2>&1; echo x > /mnt/new) 2>&1 | tail -1 | sed 's/^/T /'; sync; um; dmesg | grep -E 'ld2|mnt' | sed 's/^/T dmesg | /'"; sb "after the refused update"; cksum d.img
	boot $V "$D" '(cd /dev; sh MAKEDEV fss) > /dev/null 2>&1; fs -n -f; mt -r; mkdir -p /s; fssconfig -c fss1 /mnt /mnt/s0; mount -t ffs -r /dev/fss1 /s; echo T $(cksum < /mnt/big) now; echo T $(cksum < /s/big) in the snapshot; umount /s; fssconfig -u fss1; um'
done
