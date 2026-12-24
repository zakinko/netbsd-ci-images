#!/bin/sh
# ubuntu で走る: fullforce.sh <kernel の名前>: 間接 block の多い file を、写す空きの無い fs で消す時に、一番大きい transaction を測る。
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
for O in 1 2; do for n in 200 400 1000; do
	# UFS2 の 4K block なら一つの間接 block は 2 MB、UFS1 なら 4 MB。1 block ずつ置いて、間接 block だけが多い file を作る
	s=$((O == 1 ? 1024 : 512)); echo "#### $V UFS$O $n indirect blocks, no space for the copy"; new 1024m
	boot 600 "$P newfs -I -O$O -b 4096 -f 4096 -m 0 -s 1024m /dev/rld2d > /dev/null; mt -o log; dumpfs -s /dev/rld2d 2> /dev/null | grep -i journal | sed 's/^/T /'; mkdir /mnt/d; i=0; while [ \$i -lt $n ]; do dd if=/dev/zero of=/mnt/d/sparse bs=4k count=1 seek=\$((i * $s + $s + 12)) conv=notrunc 2> /dev/null; i=\$((i + 1)); done; echo x > /mnt/d/x; sync; ls -ls /mnt/d | sed 's/^/T /'
fc fss0 /mnt/s0; echo y > /mnt/d/x; : > /mnt/d/new; touch /mnt/d/sparse; sync; sync; sleep 1; fill fill; umount /mnt; mt -o log
sysctl -w vfs.wapbl.verbose_commit=1 > /dev/null; rm /mnt/d/sparse; echo T rm exit \$?; sync; sync; sysctl -w vfs.wapbl.verbose_commit=0 > /dev/null; ls /mnt/d | sed 's/^/T left /'; echo T free \$(df -k /mnt | tail -1); rm -f /mnt/s0; echo T rm snapshot exit \$?; um; fs -n -f"
	echo "largest transactions:" $(grep -a 'this transaction' l | sed 's/.*= //; s/ .*//' | sort -rn | head -3) "forced lines:" $(grep -ac 'forced dealloc' l)
done; done
exit 0
