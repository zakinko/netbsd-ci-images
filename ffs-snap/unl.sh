#!/bin/sh
# ubuntu で走る: unl.sh <kernel の名前>: snapshot を作り、間接 block の在る file を開いたまま消し、もう一つ snapshot を作る。
V=$1; sh ffs-interop/root.sh $V; sudo cp ffs-snap/rc-cmd root/etc/rc; echo $V | sudo tee root/testver > /dev/null
truncate -s 1500m root.raw; sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F root.raw; sudo chmod 666 root.raw; sudo rm -rf root
for L in '-o log' ''; do for O in 1 2; do
	echo "#### $V UFS$O ${L:-nolog}"; rm -f d.img; truncate -s 256m d.img
	cat > cmd <<EOC
sysctl -qw ddb.onpanic=0; (cd /dev; sh MAKEDEV fss) > /dev/null 2>&1
newfs -I -O$O -s 256m /dev/rld2d > /dev/null; mt $L
dd if=/dev/urandom of=/mnt/big bs=64k count=16 2> /dev/null; put a 20; sync
fssconfig -c fss0 /mnt /mnt/s1; echo T snapshot 1 exit \$?; fssconfig -u fss0
exec 4< /mnt/big; rm /mnt/big
fssconfig -c fss0 /mnt /mnt/s2; echo T snapshot 2 exit \$?; fssconfig -u fss0
exec 4<&-; chk a 20; rm -f /mnt/s1 /mnt/s2; echo T rm exit \$?; um; fs -n -f
EOC
	truncate -s 64k cmd; rm -f l
	timeout -k 5 100 qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 2 -m 1024 -kernel in/$V/netbsd -append "console=com root=ld0d rw" \
	    -drive if=none,id=k0,format=raw,file=root.raw,snapshot=on -device virtio-blk-pci,drive=k0 \
	    -drive if=none,id=k1,format=raw,file=cmd -device virtio-blk-pci,drive=k1 \
	    -drive if=none,id=k2,format=raw,file=d.img -device virtio-blk-pci,drive=k2 \
	    -display none -serial file:l -monitor none -no-reboot < /dev/null
	tr -d '\r' < l | grep -aE '^T |panic|KASSERT|^\S+\(\)|\+0x' | cut -c1-260 | sed "s/^/$V   /"
	tr -d '\r' < l | grep -aA24 'panic: ' | python3 ffs-snap/sym.py in/$V/netbsd | head -24
done; done
exit 0
