#!/bin/sh
# ubuntu で走る: lost.sh <kernel の名前>: 空きの無い fs で一つ rm すると、その前に作った他の file まで無くなるか (-o log)。
V=$1; sh ffs-interop/root.sh $V; sudo cp ffs-snap/rc-cmd root/etc/rc; echo $V | sudo tee root/testver > /dev/null
truncate -s 1500m root.raw; sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F root.raw; sudo chmod 666 root.raw; sudo rm -rf root
for L in '-o log' ''; do for O in 1 2; do
	echo "#### $V UFS$O ${L:-nolog}"; rm -f d.img; truncate -s 512m d.img
	cat > cmd <<EOF
sysctl -qw ddb.onpanic=0; (cd /dev; sh MAKEDEV fss) > /dev/null 2>&1
newfs -I -O$O -s 64m /dev/rld2d > /dev/null; mt $L
mkdir /mnt/a /mnt/b /mnt/c; i=0; while [ \$i -lt 400 ]; do echo x > /mnt/a/\$i; i=\$((i + 1)); done; sync; sync
fssconfig -c fss0 /mnt /mnt/s0; echo T snapshot exit \$?; fssconfig -u fss0
: > /mnt/b/first; rm /mnt/a/0; sync; sync; sleep 1
dd if=/dev/zero of=/mnt/fill bs=8k > /dev/null 2>&1; dd if=/dev/zero of=/mnt/fill2 bs=512 > /dev/null 2>&1; sync; sync; sleep 1
echo T free \$(df -k /mnt | tail -1)
i=0; while [ \$i -lt 20 ]; do ln /mnt/b/first /mnt/b/l\$i; i=\$((i + 1)); done
echo T links before \$(ls /mnt/b | wc -l)
rm /mnt/a/399; echo T rm exit \$?
echo T links after \$(ls /mnt/b | wc -l)
rm -f /mnt/s0; echo T rm snapshot exit \$?; echo T free \$(df -k /mnt | tail -1)
echo T links at the end \$(ls /mnt/b | wc -l); um; fs -n -f
EOF
	truncate -s 64k cmd; rm -f l
	timeout -k 5 200 qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 2 -m 1024 -kernel in/$V/netbsd -append "console=com root=ld0d rw" \
	    -drive if=none,id=k0,format=raw,file=root.raw,snapshot=on -device virtio-blk-pci,drive=k0 \
	    -drive if=none,id=k1,format=raw,file=cmd -device virtio-blk-pci,drive=k1 \
	    -drive if=none,id=k2,format=raw,file=d.img -device virtio-blk-pci,drive=k2 \
	    -display none -serial file:l -monitor none -no-reboot
	tr -d '\r' < l | grep -aE '^T |panic|KASSERT|CGLOST|BUFLOST' | cut -c1-300 | sed "s/^/$V   /"
done; done
exit 0
