#!/bin/sh
# ubuntu で走る: bad.sh <kernel の名前>: 書けない sector が一つある disk での replay と、quota の欄が壊れた fs の rw への更新。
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
# 根の directory の inode (2 番、256 byte ずつ) の sector。log には必ず入っている
s=$(( ($(g32 16) << $(g32 100)) + 1 )); echo "$V   bad sector $s"
# log に commit した後、元の場所へ書く前に落ちた形にする: 根の inode の sector だけを newfs の直後の中身に戻す
dd if=empty.img of=d.img bs=512 skip=$s seek=$s count=1 conv=notrunc 2> /dev/null; cp d.img crashed.img
echo "#### $V: control, good disk"; boot $V "$D" 'mt -r; mt -u -o rw; um'; back
printf '[inject-error]\nevent = "none"\niotype = "write"\nerrno = "5"\nsector = "%d"\n' $s > bd.conf
for c in 'mt -r; mt -u -o rw; echo T $(mount | tail -1); sleep 5; dmesg | grep -i error | tail -2 | sed "s/^/T dmesg | /"; um' 'mt -r; mt -u -o rw; echo T $(mount | tail -1); sleep 45; echo KILLME; sleep 100' 'mt -o log; echo T $(mount | tail -1); um' 'fs -y; dmesg | grep -i error | tail -2 | sed "s/^/T dmesg | /"'; do
	echo "#### $V: bad sector: $c"; cp crashed.img d.img; boot $V "$B" "$c"; sb "after the bad sector"; back
done
for w in magic inode; do for L in '' ,log; do
	echo "#### $V: quota $w rw$L"; rm -f d.img; truncate -s 160m d.img
	boot $V "$D" "newfs -I -O2 -q user /dev/rld2d > /dev/null; mt -o rw$L; put a 300; put b 300; um"; echo "$V   quota magic $(g32 904) flags $(g32 908) inode $(g32 912)"; m=$(g32 904); i=$(g32 912)
	[ $w = magic ] && poke 904 I 0 || poke 912 Q 1000
	boot $V "$D" "mt -r; mt -u -o rw$L; echo T \$(mount | tail -1); (echo x > /mnt/x) 2>&1 | sed 's/^/T /'; ls /mnt | tr '\n' ' '; sleep 45; dmesg | grep -iE 'quota|written|ld2' | sed 's/^/T dmesg | /'; um; mt -r; mt -u -o rw$L; um"; sb "after the failed update"
	poke 904 I $m; poke 912 Q $i; back
done; done
