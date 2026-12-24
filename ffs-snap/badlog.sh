#!/bin/sh
# ubuntu で走る: badlog.sh <kernel の名前>: log の header が読めない fs を mount -f -r し、rw への更新を断られた後の umount が superblock を変えるか。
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
B="-blockdev driver=file,node-name=f0,filename=d.img -blockdev driver=raw,node-name=r0,file=f0 -blockdev driver=blkdebug,node-name=k2,image=r0,config=bd.conf"
g32() { od -An -tu4 -j $((65536 + $1)) -N 4 d.img | tr -d ' '; }
poke() { python3 -c "import sys,struct; f=open('d.img','r+b'); f.seek(65536+$1); f.write(struct.pack('<$2',$3))"; }
back() { cp d.img e.img; boot $V "$D" 'mt && { chk a 300; chk b 300; um; fs -n -f; }'; sb after; cp e.img d.img; boot $V "$D" 'fs -p; fs -n -f'; }
rm -f d.img; truncate -s 160m d.img; boot $V "$D" "newfs -I -O2 /dev/rld2d > /dev/null"; cp d.img empty.img
boot $V "$D" "mt -o log; put a 300; sync; put b 300; sync; mkdir /mnt/c; sync; echo KILLME; sleep 100"; sb crashed
cp d.img crashed.img; L=$(./sbr d.img | sed 's/.*jloc \([0-9]*\),\([0-9]*\),\([0-9]*\).*/\1 \2 \3/'); echo "$V   log $L"
for c in 2 1; do
	echo "#### $V: unreadable log header, fs_clean $c"; cp crashed.img d.img; set -- $L
	dd if=/dev/zero of=d.img bs=$3 seek=$1 count=2 conv=notrunc 2> /dev/null; dd if=/dev/zero of=d.img bs=$3 seek=$(($1 + $2 - 2)) count=2 conv=notrunc 2> /dev/null
	dd if=/dev/zero of=d.img bs=$3 seek=$1 count=$2 conv=notrunc 2> /dev/null
	poke 209 B $c; sb before
	boot $V "$D" 'mt -r; mt -f -r; mt -u -o rw; echo T $(mount | tail -1); sleep 35; um; dmesg | grep -E "ld2|mnt" | sed "s/^/T dmesg | /"'; sb "after the unmount"; boot $V "$D" 'fs -p; fs -n -f'
done
