#!/bin/sh
# ubuntu で走る: race.sh <kernel の名前>: snapshot を作っている間に、消した program の process を終わらせる。最後の参照を snapshot の側が手放すと、端数の block が知らされずに空く。その後、写しで空きを使い切る。
V=$1; sh ffs-interop/root.sh $V; sudo cp ffs-snap/rc-cmd root/etc/rc; echo $V | sudo tee root/testver > /dev/null
truncate -s 1500m root.raw; sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F root.raw; sudo chmod 666 root.raw; sudo rm -rf root
for L in '-o log' ''; do for O in 1 2; do for t in 1 2 3; do
	echo "#### $V UFS$O ${L:-nolog} $t"; rm -f d.img; truncate -s 128m d.img
	cat > cmd <<EOC
sysctl -qw ddb.onpanic=0; (cd /dev; sh MAKEDEV fss) > /dev/null 2>&1
newfs -I -O$O -s 128m /dev/rld2d > /dev/null; tunefs -l 1m /dev/rld2d > /dev/null 2>&1; mt $L
ls -l /bin/sleep | awk '{ print "T size of sleep", \$5 }'
dd if=/dev/urandom of=/mnt/old bs=64k count=800 2> /dev/null; mkdir /mnt/x
fssconfig -c fss0 /mnt /mnt/s1; echo T snapshot 1 exit \$?; fssconfig -u fss0
i=0; P=; while [ \$i -lt 30 ]; do (cat /bin/sleep; dd if=/dev/zero bs=1k count=3 2> /dev/null) > /mnt/x/\$i; chmod 755 /mnt/x/\$i; /mnt/x/\$i 300 & P="\$P \$!"; i=\$((i + 1)); done; sleep 1; rm -f /mnt/x/*; sync
(sleep 1; sleep $t; kill \$P) &
fssconfig -c fss0 /mnt /mnt/s2; echo T snapshot 2 exit \$?; fssconfig -u fss0; sleep 3; sync
dmesg | grep SNAPTEST | awk '{ n++; if (\$NF == 1) l++ } END { print "T unlinked files seen", n + 0, "last reference", l + 0 }'
dd if=/dev/zero of=/mnt/old bs=64k count=800 conv=notrunc 2> /var/shm/e; sync; echo T overwrite exit \$? \$(head -1 /var/shm/e); df -k /mnt | tail -1 | sed 's/^/T /'
rm -f /mnt/s1 /mnt/s2; echo T rm exit \$?; um; fs -n -f
EOC
	truncate -s 64k cmd; rm -f l
	timeout -k 5 150 qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 4 -m 1024 -kernel in/$V/netbsd -append "console=com root=ld0d rw" \
	    -drive if=none,id=k0,format=raw,file=root.raw,snapshot=on -device virtio-blk-pci,drive=k0 \
	    -drive if=none,id=k1,format=raw,file=cmd -device virtio-blk-pci,drive=k1 \
	    -drive if=none,id=k2,format=raw,file=d.img -device virtio-blk-pci,drive=k2 \
	    -display none -serial file:l -monitor none -no-reboot < /dev/null
	tr -d '\r' < l | grep -aE '^T |panic|KASSERT' | cut -c1-260 | sed "s/^/$V   /"
	grep -aq 'T END' l || echo "$V   NOT FINISHED"
	tr -d '\r' < l | grep -aA24 'panic: ' | python3 ffs-snap/sym.py in/$V/netbsd | head -24
done; done; done
exit 0
