#!/bin/sh
# ubuntu で走る: fulleb.sh <kernel の名前>: 開いたまま消した file の inode が、空きが無くて片付かない時の umount。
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
for O in 1 2; do for L in '-o log' ''; do
	echo "#### $V UFS$O ${L:-nolog} unlinked and open, no space at the last close"; new 256m
	boot 200 "$P newfs -I -O$O -s 128m /dev/rld2d > /dev/null; mt $L; mkdir /mnt/a; i=0; while [ \$i -lt 400 ]; do echo x > /mnt/a/\$i; i=\$((i + 1)); done; dd if=/dev/zero of=/mnt/a/big bs=64k count=40 2> /dev/null; sync
fc fss0 /mnt/s0; exec 4< /mnt/a/399; exec 5< /mnt/a/big; rm /mnt/a/399 /mnt/a/big; echo T rm exit \$?; sync; fc fss1 /mnt/s1; sync; sync; sleep 1; fill fill
exec 4<&-; exec 5<&-; echo T closed; sync; um; mount | grep mnt | sed 's/^/T still /'; [ -z \"\$(mount | grep mnt)\" ] || { umount -f /mnt; echo T forced exit \$?; }; fs -n -f; mt $L; rm -f /mnt/s0 /mnt/s1; echo T rm exit \$?; um; fs -y -f; fs -n -f"
	echo "#### $V UFS$O ${L:-nolog} only the inode block needs a copy, no space"; new 256m
	boot 200 "$P newfs -I -O$O -s 128m /dev/rld2d > /dev/null; mt $L; mkdir /mnt/a /mnt/b; i=0; while [ \$i -lt 400 ]; do echo x > /mnt/b/\$i; i=\$((i + 1)); done; mv /mnt/b/399 /mnt/a/f; sync
fc fss0 /mnt/s0; echo y > /mnt/a/g; rm /mnt/a/g; sync; sync; sleep 1; fill fill; ls -li /mnt/a/f /mnt/b/1 | sed 's/^/T /'
rm /mnt/a/f; echo T rm exit \$?; ls /mnt/a | sed 's/^/T left /'; sync; um; mount | grep mnt | sed 's/^/T still /'; [ -z \"\$(mount | grep mnt)\" ] || { rm -f /mnt/s0; echo T rm snapshot exit \$?; um; }; [ -z \"\$(mount | grep mnt)\" ] || { umount -f /mnt; echo T forced exit \$?; }; fs -n -f; mt $L; rm -f /mnt/s0; echo T rm exit \$?; um; fs -y -f; fs -n -f"
done; done
exit 0
