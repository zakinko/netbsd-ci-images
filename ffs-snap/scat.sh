#!/bin/sh
# ubuntu で走る: scat.sh <kernel の名前>: 2 MB に一つの空きに block が散らばった file と directory を、snapshot の在る fs で消し、transaction が log に入るかを見る。
V=$1; sh ffs-interop/root.sh $V; sudo cp ffs-snap/rc-cmd root/etc/rc; echo $V | sudo tee root/testver > /dev/null
truncate -s 1500m root.raw; sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F root.raw; sudo chmod 666 root.raw; sudo rm -rf root
boot() {	# 秒 命令。KILLME が出たらすぐ電源を切る
	echo "$2" > cmd; truncate -s 64k cmd; rm -f l
	qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 4 -m 1024 -kernel in/$V/netbsd -append "console=com root=ld0d rw" \
	    -drive if=none,id=k0,format=raw,file=root.raw,snapshot=on -device virtio-blk-pci,drive=k0 \
	    -drive if=none,id=k1,format=raw,file=cmd -device virtio-blk-pci,drive=k1 \
	    -drive if=none,id=k2,format=raw,file=d.img -device virtio-blk-pci,drive=k2 \
	    -display none -serial file:l -monitor none -no-reboot & q=$!; n=0
	while kill -0 $q 2> /dev/null && [ $n -lt $(($1 * 10)) ]; do grep -aq KILLME l 2> /dev/null && break; sleep 0.1; n=$((n + 1)); done
	[ $n -lt $(($1 * 10)) ] || echo "$V   TIMEOUT"
	kill -9 $q 2> /dev/null; wait $q 2> /dev/null; tr -d '\r' < l > l.t; mv l.t l
	grep -aE '^T |panic|KASSERT|fault' l | grep -v KILLME | cut -c1-400 | sed "s/^/$V   /"
	grep -aA14 -m1 'panic' l | python3 ffs-snap/sym.py in/$V/netbsd | head -14 | sed "s/^/$V   /"
}
new() { rm -f d.img; truncate -s 1024m d.img; }
P='sysctl -qw ddb.onpanic=0; (cd /dev; sh MAKEDEV fss) > /dev/null 2>&1; fc() { fssconfig -c $1 /mnt $2 > /var/shm/o 2>&1; echo "T snapshot exit $? $(head -1 /var/shm/o)"; fssconfig -u $1; }
'
A=$(printf '%0240d' 0)
# 「大きい file (500 block と間接 block)」と「1 block の file」を同じ directory に交互に作り、空きを使い切ってから 1 block の方を全部消す
I="newfs -I -O2 -b 4096 -f 4096 -m 0 -i 32768 -s 1024m /dev/rld2d > /dev/null; mt -o async; mkdir /mnt/f; i=0
while dd if=/dev/zero of=/mnt/f/\$i bs=4k count=500 2> /dev/null && echo x > /mnt/f/s\$i; do i=\$((i + 1)); done; sync; echo T filled with \$i files; dd if=/dev/zero of=/mnt/f/rest bs=4k 2> /dev/null
sync; rm /mnt/f/s*; sync; echo T free \$(df -k /mnt | tail -1)"
S="i=0; while [ \$i -lt 100 ]; do rm /mnt/f/\$((i + 5)); i=\$((i + 1)); done; sync; um; mt -o log; sleep 1; dumpfs -s /dev/rld2d 2> /dev/null | grep -iE 'journal|loc[0-3]' | sed 's/^/T /'"
E="sync; sync; sysctl -w vfs.wapbl.verbose_commit=0 > /dev/null; echo T alive; rm -f /mnt/s?; um; fs -n -f"
for k in ${2:-1 2 4 8 u}; do
	F="i=0; while [ \$i -lt $k ]; do fc fss\$((i % 4)) /mnt/s\$i; i=\$((i + 1)); done; sync; sync; sleep 1; echo T free \$(df -k /mnt | tail -1); sysctl -w vfs.wapbl.verbose_commit=1 > /dev/null"
	[ $k != u ] || F="fssconfig -c -x fss0 /mnt /mnt/su; echo T unlinked snapshot exit \$?; sync; sync; sleep 1; sysctl -w vfs.wapbl.verbose_commit=1 > /dev/null"
	U=; [ $k != u ] || U="fssconfig -u fss0;"
	echo "#### $V a scattered file, $k snapshots"; new
	boot 900 "$P $I; dd if=/dev/zero of=/mnt/B bs=4k count=420 2> /dev/null; sync; ls -ls /mnt/B | sed 's/^/T /'; $S; $F; rm /mnt/B; echo T rm exit \$?; $U $E"
	echo "largest transactions:" $(grep -a 'this transaction' l | sed 's/.*= //; s/ .*//' | sort -rn | head -3)
	echo "#### $V a scattered directory, $k snapshots"; new
	boot 900 "$P $I; mkdir /mnt/D; cd /mnt/D; i=0; while [ \$i -lt 6300 ]; do : > \$i$A; i=\$((i + 1)); done; echo T made; ls -a | tail -n +3 | xargs rm; cd /; sync; ls -lsd /mnt/D | sed 's/^/T /'; $S; $F; rmdir /mnt/D; echo T rmdir exit \$?; $U $E"
	echo "largest transactions:" $(grep -a 'this transaction' l | sed 's/.*= //; s/ .*//' | sort -rn | head -3)
done
