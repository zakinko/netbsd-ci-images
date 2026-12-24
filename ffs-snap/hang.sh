#!/bin/sh
# ubuntu で走る: hang.sh <kernel の名前>: 一杯になった後に起動し直し、snapshot の rm がどこで止まるかを ddb で見る。と、400 MB の重い負荷の時の空き。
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
new() { rm -f d.img; truncate -s 512m d.img; }
P='sysctl -qw ddb.onpanic=0; (cd /dev; sh MAKEDEV fss) > /dev/null 2>&1; fc() { fssconfig -c $1 /mnt $2 > /var/shm/o 2>&1; echo "T snapshot exit $? $(head -1 /var/shm/o)"; fssconfig -u $1; }
'
for L in '' '-o log'; do
	echo "#### $V ${L:-nolog}: fill the disk with copies, reboot, remove the snapshot"; new
	boot 300 "$P newfs -I -O2 -s 64m /dev/rld2d > /dev/null; mt $L; dd if=/dev/zero of=/mnt/old bs=64k count=600 2> /dev/null; echo x > /mnt/new; sync; sync; fc fss0 /mnt/s0; for b in 0 1; do i=\$b; while [ \$i -lt 4800 ]; do dd if=/dev/zero of=/mnt/old bs=8k count=1 seek=\$i conv=notrunc 2> /dev/null; i=\$((i + 2)); done; sync; done; echo T \$(df -k /mnt | tail -1); um; fs -n -f"
	echo "sysctl -qw ddb.fromconsole=1; sysctl -qw ddb.lines=0; mt $L; echo T \$(df -k /mnt | tail -1); rm -f /mnt/s0 2>&1 | sed 's/^/T again: /'; echo T left \$(ls /mnt)" > cmd; truncate -s 64k cmd
	python3 ffs-snap/ddb.py in/$V/netbsd d.img 60 rm > o; python3 ffs-snap/sym.py in/$V/netbsd < o > o.sym; cat o; echo; cat o.sym; rm -f ser mon
done
S='newfs -I -O2 -s 400m /dev/rld2d > /dev/null; tunefs -l 2m /dev/rld2d > /dev/null 2>&1; mt -o log
w() { i=0; while [ ! -e /var/shm/stop ]; do i=$((i + 1)); mkdir -p /mnt/w$1; dd if=/dev/zero of=/mnt/w$1/a$((i % 7)) bs=64k count=$((i * 13 % 90 + 1)) 2> /dev/null; dd if=/dev/zero of=/mnt/w$1/big bs=16k count=20 seek=$((i * 97 % 1500)) conv=notrunc 2> /dev/null; rm -f /mnt/w$1/a$(((i + 3) % 7)); put w$1/p$((i % 3)) 40; [ $((i % 5)) != 0 ] || rm -rf /mnt/w$1/p$((i % 3)); done; echo "T worker $1 loops $i"; }
(while [ ! -e /var/shm/stop ]; do echo "T free $(df -k /mnt | tail -1 | tr -s " ")"; sleep 1; done) &
for k in 1 2 3 4; do w $k & done; n=0
while [ $n -lt 14 ]; do for s in 0 1 2; do sleep 2; rm -f /mnt/s$s; fc fss$s /mnt/s$s > /dev/null; done; n=$((n + 1)); done; touch /var/shm/stop; wait; um'
[ "${STRESS:-1}" = 0 ] || for r in 1 2 3 4 5 6; do
	echo "#### $V stress on a 400 MB file system $r"; rm -f d.img; truncate -s 512m d.img
	boot 400 "$P $S" > o; grep -av 'T free' o; ! grep -aq panic l || { echo 'console before the panic:'; grep -aB25 -A3 -m1 'panic' l | cat -v | cut -c1-200; }; echo "lowest free (KB):"; grep -a 'T free' o | awk '{print $6}' | sort -n | head -3 | tr '\n' ' '; echo; echo "last lines before the end:"; grep -a 'T free' o | tail -4
	echo "file system full: $(grep -ac 'file system full\|filesystem full' l)"; grep -a 'unlinked ino' l
done
exit 0
