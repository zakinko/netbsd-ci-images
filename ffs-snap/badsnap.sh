#!/bin/sh
# ubuntu で走る: badsnap.sh <kernel の名前>: 壊れた snapshot の在る fs を mount し、書き、新しい snapshot を作り、全部消す。
V=$1; sh ffs-interop/root.sh $V; sudo cp ffs-snap/rc-cmd root/etc/rc; echo $V | sudo tee root/testver > /dev/null
truncate -s 1500m root.raw; sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F root.raw; sudo chmod 666 root.raw; sudo rm -rf root
boot() {	# 秒。cmd を走らせて l に残す
	truncate -s 64k cmd; rm -f l
	timeout -k 5 $1 qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 2 -m 1024 -kernel in/$V/netbsd -append "console=com root=ld0d rw" \
	    -drive if=none,id=k0,format=raw,file=root.raw,snapshot=on -device virtio-blk-pci,drive=k0 \
	    -drive if=none,id=k1,format=raw,file=cmd -device virtio-blk-pci,drive=k1 \
	    -drive if=none,id=k2,format=raw,file=$2 -device virtio-blk-pci,drive=k2 \
	    -display none -serial file:l -monitor none -no-reboot < /dev/null; r=$?
	tr -d '\r' < l | grep -aE '^T |panic|KASSERT|assertion|ffs_snapshot_mount|bad size|ino.* has' | cut -c1-260 | sed "s/^/$V   /"
	[ $r = 0 ] && grep -aq '^T END' l || { echo "$V   NOT FINISHED (qemu $r)"; tail -4 l | cut -c1-200; }
}
cat > cases <<'EOT'
s1 - - -
s1 0 - -
s2 0 - -
s1 0 - 0
s2 0 - 0
s1 1 - -
s1 100 - -
s2 100 - -
s1 100 - 0
s2 100 - 0
s1 - 0 0
s1 trunc - -
s2 trunc - -
s1 trunc - 0
s2 trunc - 0
s1 1000000 - -
s2 - 0 -
s2 - 1 -
s2 - -1 -
s2 - n1 -
s2 - n -
s1 - 1099511627776 -
s1 1125899906842624 n -
s1 1125899906842624 n1 -
s1 1125899906842624 268435456 -
s2 1125899906842624 268435457 -
s2 1125899906842624 536870914 -
s2 1125899906842624 2305843009213693954 -
s2 9223372036854775807 n1 -
s1 -1 n1 -
s1 1125899906842624 - -
s2 1125899906842624 - -
s2 1125899906842624 - 0
EOT
for O in 1 2; do for G in '' '-o log'; do	# G は image を作った時。log が在ると、次の mount は最初から log を使う
	rm -f good.img; truncate -s 96m good.img
	cat > cmd <<EOC
sysctl -qw ddb.onpanic=0; (cd /dev; sh MAKEDEV fss) > /dev/null 2>&1
newfs -I -O$O -s 96m /dev/rld2d > /dev/null; mt $G
put a 300; put b 300; sync
fssconfig -c fss0 /mnt /mnt/s1; fssconfig -u fss0; put a1 300; rm -r /mnt/a/1*; sync
fssconfig -c fss0 /mnt /mnt/s2; fssconfig -u fss0; sync; um; fs -n -f
EOC
	echo "#### $V UFS$O made with ${G:-nolog}"; boot 120 good.img
	for L in '' '-o log'; do [ -z "$G" ] || [ -n "$L" ] || continue; while read W Z N K; do
		echo "#### $V UFS$O ${G:+made with log, }${L:-nolog} $W size $Z list $N links $K"
		python3 ffs-snap/badsnap.py good.img d.img $W $Z $N $K
		cat > cmd <<EOC
sysctl -qw ddb.onpanic=0; (cd /dev; sh MAKEDEV fss) > /dev/null 2>&1
mt $L; dmesg | grep ffs_snapshot | sed 's/^/T /'
rm -r /mnt/b; sync; put c 300; sync; echo T written
fssconfig -c fss1 /mnt /mnt/$W > /dev/null 2>&1; echo "T use the damaged one: exit \$?"; fssconfig -u fss1 2> /dev/null
fssconfig -c fss0 /mnt /mnt/s3; echo T new snapshot exit \$?
rm -r /mnt/c; put e 300; sync; mkdir -p /var/shm/m; mount -r -t ffs /dev/fss0 /var/shm/m; echo T mount of the snapshot exit \$?
j=0; g=0; while [ \$j -lt 300 ]; do read x < /var/shm/m/c/\$j && [ "\$x" = "c \$j" ] || g=\$((g + 1)); j=\$((j + 1)); done 2> /dev/null; echo "T files in the new snapshot: wrong \$g"
umount /var/shm/m; fssconfig -u fss0
um; mt $L
for s in s1 s2 s3; do [ ! -e /mnt/\$s ] || { rm -f /mnt/\$s; echo T rm \$s exit \$?; sync; }; done
put f 300; sync; um; fs -n -f
EOC
		boot 60 d.img
	done < cases; done
done; done
exit 0
