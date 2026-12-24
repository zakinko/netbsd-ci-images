#!/bin/sh
# ubuntu で走る: stress.sh <kernel の名前>: snapshot を三つ回しながら四つの仕事で書いては消す。広さを変え、trunk も空きを使い切る所まで持っていく。心拍の検査 (heartbeat) は、遅い serial への表示で落ちるので切る。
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
	grep -aE -A16 'CGLOST|CGOVER|BUFLOST|WRERR' l | head -90 | python3 ffs-snap/sym.py in/$V/netbsd | cut -c1-200 | sed "s/^/$V   D /"
	grep -aA14 -m1 'panic' l | python3 ffs-snap/sym.py in/$V/netbsd | head -14 | sed "s/^/$V   /"
}
new() { rm -f d.img; truncate -s 512m d.img; }
P='sysctl -qw ddb.onpanic=0; (cd /dev; sh MAKEDEV fss) > /dev/null 2>&1; fc() { fssconfig -c $1 /mnt $2 > /var/shm/o 2>&1; echo "T snapshot exit $? $(head -1 /var/shm/o)"; fssconfig -u $1; }
'
for SZ in ${SIZES:-400 300 240 400 300 240 200}; do
S='sysctl -qw kern.heartbeat.max_period=0; newfs -I -O2 -s '"$SZ"'m /dev/rld2d > /dev/null; tunefs -l 2m /dev/rld2d > /dev/null 2>&1; mt -o log
w() { i=0; while [ ! -e /var/shm/stop ]; do i=$((i + 1)); mkdir -p /mnt/w$1; dd if=/dev/zero of=/mnt/w$1/a$((i % 7)) bs=64k count=$((i * 13 % 90 + 1)) 2> /dev/null; dd if=/dev/zero of=/mnt/w$1/big bs=16k count=20 seek=$((i * 97 % 1500)) conv=notrunc 2> /dev/null; rm -f /mnt/w$1/a$(((i + 3) % 7)); put w$1/p$((i % 3)) 40; [ $((i % 5)) != 0 ] || rm -rf /mnt/w$1/p$((i % 3)); done; echo "T worker $1 loops $i"; }
(while [ ! -e /var/shm/stop ]; do echo "T free $(df -k /mnt | tail -1 | tr -s " ")"; sleep 1; done) &
for k in 1 2 3 4; do w $k & done; n=0
while [ $n -lt 14 ]; do for s in 0 1 2; do sleep 2; rm -f /mnt/s$s; fc fss$s /mnt/s$s > /dev/null; done; n=$((n + 1)); done; touch /var/shm/stop; wait; um; fs -n -f'
	echo "#### $V stress on a $SZ MB file system"; rm -f d.img; truncate -s 512m d.img
	if [ -n "${DDB:-}" ]; then	# 止まる所を ddb で見る
		echo "sysctl -qw ddb.fromconsole=1; sysctl -qw ddb.lines=0; $P $S" > cmd; truncate -s 64k cmd; rm -f ser mon
		python3 ffs-snap/ddb.py in/$V/netbsd d.img "$DDB" 'rm|dd|mkdir|fssconfig|sh|ioflush' > o; python3 ffs-snap/sym.py in/$V/netbsd < o | cut -c1-150; tail -c 3000 l; continue
	fi
	boot 400 "$P $S" > o; grep -av 'T free' o; echo "free: $(grep -a 'T free' o | awk '{print $6}' | sort -n | head -5 | tr '\n' ' ') file system full: $(grep -ac 'file system full' l)"
	grep -aq 'T END' l || { echo 'the last console lines:'; tr -d '\000' < l | tail -75 | cut -c1-160; echo 'symbols:'; tr -d '\000' < l | tail -45 | python3 ffs-snap/sym.py in/$V/netbsd | tail -30; }
done
exit 0
