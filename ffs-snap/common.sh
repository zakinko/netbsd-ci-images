# ubuntu で走る script が読み込む: guest の root を作り、boot 秒 命令 で一回起動する。KILLME が出たら電源を切る。
sh ffs-interop/root.sh $V; sudo cp ffs-snap/rc-cmd root/etc/rc; echo $V | sudo tee root/testver > /dev/null
truncate -s 1500m root.raw; sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F root.raw; sudo chmod 666 root.raw; sudo rm -rf root
boot() {
	printf '%s\n' "$2" > cmd; truncate -s 64k cmd; rm -f l
	qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 4 -m ${MEM:-1024} -kernel in/$V/netbsd -append "console=com root=ld0d rw" \
	    -drive if=none,id=k0,format=raw,file=root.raw,snapshot=on -device virtio-blk-pci,drive=k0 \
	    -drive if=none,id=k1,format=raw,file=cmd -device virtio-blk-pci,drive=k1 \
	    -drive if=none,id=k2,format=raw,file=${DISK:-d.img},throttling.iops-total=${IOPS:-1000000} -device virtio-blk-pci,drive=k2 \
	    -display none -serial file:l -monitor none -no-reboot & q=$!; n=0
	while kill -0 $q 2> /dev/null && [ $n -lt $(($1 * 10)) ]; do grep -aq KILLME l 2> /dev/null && break; sleep 0.1; n=$((n + 1)); done
	[ $n -lt $(($1 * 10)) ] || echo "$V   TIMEOUT"
	kill -9 $q 2> /dev/null; wait $q 2> /dev/null; tr -d '\r' < l > l.t; mv l.t l
	grep -aE '^T |panic|KASSERT|fault|forced dealloc' l | grep -v KILLME | cut -c1-300 | sed "s/^/$V   /"
	grep -aA14 -m1 'panic' l | python3 ffs-snap/sym.py in/$V/netbsd | head -14 | sed "s/^/$V   /"
}
new() { rm -f d.img; truncate -s $1 d.img; }
big() { echo "largest transactions:" $(grep -a 'this transaction' l | sed 's/.*= //; s/ .*//' | sort -rn | head -3); }
P='sysctl -qw ddb.onpanic=0; (cd /dev; sh MAKEDEV fss) > /dev/null 2>&1; fc() { fssconfig -c $1 /mnt $2 > /var/shm/o 2>&1; echo "T snapshot exit $? $(head -1 /var/shm/o)"; fssconfig -u $1; }
fill() { dd if=/dev/zero of=/mnt/$1 bs=8k > /dev/null 2>&1; dd if=/dev/zero of=/mnt/${1}2 bs=512 > /dev/null 2>&1; sync; sync; sleep 1; echo T free $(df -k /mnt | tail -1); }
insnap() { mkdir -p /snap; fssconfig fss3 /mnt $1; mount -r /dev/fss3 /snap; echo "T in the snapshot: $(md5 < $2)"; umount /snap; fssconfig -u fss3; }
verb() { sysctl -w vfs.wapbl.verbose_commit=$1 > /dev/null; }
'
# scatter <block の大きさ> <間の block の数>: fs を一杯にし、離れた 1 block だけを空ける
scatter() { echo "i=0; mkdir /mnt/f /mnt/h; while dd if=/dev/zero of=/mnt/f/\$i bs=$1 count=$2 2> /dev/null && echo x > /mnt/h/\$i; do i=\$((i + 1)); done; sync; dd if=/dev/zero of=/mnt/f/rest bs=$1 2> /dev/null; sync; rm /mnt/h/*; sync; echo T holes \$i free \$(df -k /mnt | tail -1)"; }
