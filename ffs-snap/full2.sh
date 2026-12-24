#!/bin/sh
# ubuntu で走る: full2.sh <kernel の名前>: snapshot の写しで fs が一杯の時の、file の rm、短くする、書き足し、snapshot の rm。終わりの fs は fsck で見る。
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

# 写しで fs を一杯にする: old の 8k block を一つおきに、次に残りを上書きする
F='fill() { for b in 0 1; do i=$b; while [ $i -lt $1 ]; do dd if=/dev/zero of=/mnt/old bs=8k count=1 seek=$i conv=notrunc 2> /dev/null; i=$((i + 2)); done; sync; done; free full; }
free() { echo "T $1: free $(df -k /mnt | tail -1 | awk "{print \$2 - \$3}") KB"; }
ex() { "$@" > /var/shm/o 2>&1; echo "T $* exit $? $(head -1 /var/shm/o)"; }
sum() { fssconfig -c fss$1 /mnt /mnt/s$1 2>&1 | sed "s/^/T /"; mount -t ffs -r /dev/fss$1 /snap 2>&1 | sed "s/^/T /"; echo "T in s$1: $(cd /snap && cat old big a/* 2> /dev/null | cksum) $(ls /snap | wc -l) names"; umount /snap; fssconfig -u fss$1; }
mkdir -p /snap
'
mk() { echo "newfs -I -O$o -s ${1:-64}m /dev/rld2d > /dev/null; mt $L; dd if=/dev/zero of=/mnt/old bs=64k count=600 2> /dev/null; dd if=/dev/urandom of=/mnt/big bs=64k count=32 2> /dev/null; put a 200; sync; sync;"; }
T() { echo "#### $V UFS$o ${L:-nolog}: $1"; new; boot 400 "$P $F $2"; grep -a 'unlinked ino\|forced' l | sort | uniq -c | head -3; }
E='free end; ex ls /mnt; um; fs -n -f; mt; sum 0; um'
for o in 1 2; do for L in '' '-o log'; do
	T 'rm a file with indirect blocks' "$(mk) fc fss0 /mnt/s0; sum 0; echo x > /mnt/z; rm /mnt/z; touch /mnt/big; sync; sync; fill 4800; ex rm /mnt/big; $E"
	T 'rm a small file in a directory that has been copied' "$(mk) fc fss0 /mnt/s0; echo x > /mnt/a/z; rm /mnt/a/z; touch /mnt/big; sync; sync; fill 4800; ex rm /mnt/a/150; ex rm /mnt/a/20; $E"
	T 'rm the snapshot, full of copies' "$(mk) fc fss0 /mnt/s0; fill 4800; ex rm -f /mnt/s0; free 'snapshot gone'; ex rm /mnt/big; free end; um; fs -n -f"
	T 'rm the snapshot, full of a new file' "$(mk) fc fss0 /mnt/s0; dd if=/dev/zero of=/mnt/new bs=64k 2> /dev/null; sync; free full; ex rm -f /mnt/s0; free 'snapshot gone'; ex rm /mnt/new; free end; um; fs -n -f"
	T 'rm three snapshots one after the other' "$(mk) for k in 0 1 2; do fc fss\$k /mnt/s\$k; echo \$k > /mnt/k\$k; done; fill 4800; for k in 1 0 2; do ex rm -f /mnt/s\$k; free \"s\$k gone\"; done; ex rm /mnt/big; free end; um; fs -n -f"
	T 'rm the snapshot while it is in use' "$(mk) fc fss0 /mnt/s0; fssconfig fss0 /mnt /mnt/s0; fill 4800; ex rm -f /mnt/s0; ex dd if=/dev/rfss0 of=/dev/null bs=64k count=100; ex fssconfig -u fss0; ex rm -f /mnt/s0; free end; um; fs -n -f"
	T 'write to and shorten an old file with indirect blocks' "$(mk) fc fss0 /mnt/s0; touch /mnt/big; sync; fill 4800; ex dd if=/dev/zero of=/mnt/big bs=64k seek=32 count=4 conv=notrunc; sync; ex dd if=/dev/zero of=/mnt/big bs=64k seek=20 count=0; ls -ls /mnt/big | sed 's/^/T /'; $E"
	T 'reboot when full, then rm the snapshot' "$(mk) fc fss0 /mnt/s0; fill 4800; um; fs -n -f"
	cp --sparse=always d.img e.img; boot 200 "$P $F mt $L; free mounted; ex rm -f /mnt/s0; free end; um; fs -n -f"
done; done
o=2; L='-o log'; new; truncate -s 1100m d.img
new() { rm -f d.img; truncate -s 1100m d.img; }
T 'rm a 700 MB file and a big directory with a small log' "newfs -I -O2 -s 1000m /dev/rld2d > /dev/null; tunefs -l 1m /dev/rld2d > /dev/null 2>&1; mt -o log; dd if=/dev/zero of=/mnt/old bs=64k count=600 2> /dev/null; dd if=/dev/zero of=/mnt/huge bs=1m count=700 2> /dev/null; put a 5000; sync; sync; fc fss0 /mnt/s0; echo x > /mnt/z; rm /mnt/z; touch /mnt/huge; sync; dd if=/dev/zero of=/mnt/new bs=64k 2> /dev/null; sync; free full; ex rm /mnt/huge; free 'huge gone'; ex rm /mnt/s0; free 'snapshot gone'; ex rm -r /mnt/a; free end; um; fs -n -f"
