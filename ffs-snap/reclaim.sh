#!/bin/sh
# ubuntu で走る: reclaim.sh <kernel の名前>: 印字を足した kernel で、汚れた buffer を持つ vnode の reclaim が ENOSPC になる時 (-o log)。
V=$1; sh ffs-interop/root.sh $V; sudo cp ffs-snap/rc-cmd root/etc/rc; echo $V | sudo tee root/testver > /dev/null
truncate -s 1500m root.raw; sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F root.raw; sudo chmod 666 root.raw; sudo rm -rf root
# e/x は間接 block を持つ穴の在る file、d は directory。どちらの inode の block も、snapshot の後は誰も触らない。
# p/k* は snapshot の後に作る file で、消すと丁度 1 block ずつ空く。
prep() {
	cat <<EOP
sysctl -qw ddb.onpanic=0; (cd /dev; sh MAKEDEV fss) > /dev/null 2>&1
newfs -I -O$O -s 64m /dev/rld2d > /dev/null; mt -o log
mkdir /mnt/b /mnt/d /mnt/e /mnt/p; : > /mnt/b/first; for i in 1 2 3 4 5 6; do ln /mnt/b/first /mnt/d/l\$i; done
i=0; while [ \$i -lt 100 ]; do echo x > /mnt/e/a\$i; i=\$((i + 1)); done
dd if=/dev/urandom of=/mnt/e/x bs=8k count=16 2> /dev/null; dd if=/dev/urandom of=/mnt/e/x bs=8k seek=40 count=1 conv=notrunc 2> /dev/null
i=0; while [ \$i -lt 100 ]; do echo x > /mnt/e/z\$i; i=\$((i + 1)); done; sync; sync; um; mt -o log
fssconfig -c fss0 /mnt /mnt/s0; echo T snapshot exit \$?; fssconfig -u fss0
i=0; while [ \$i -lt 8 ]; do dd if=/dev/zero of=/mnt/p/k\$i bs=8k count=1 2> /dev/null; i=\$((i + 1)); done
ln /mnt/b/first /mnt/b/m; rm /mnt/b/m; : > /mnt/p/o; rm /mnt/p/o; sync; sync; sleep 1
dd if=/dev/zero of=/mnt/p/fill bs=8k > /dev/null 2>&1; dd if=/dev/zero of=/mnt/p/fill2 bs=512 > /dev/null 2>&1; sync; sync; sleep 1
i=0; while [ \$i -lt $1 ]; do rm /mnt/p/k\$i; i=\$((i + 1)); done; sync; sync; sleep 1; echo T free \$(df -k /mnt | tail -1)
EOP
}
# ほかの file の変更を後から足し (その vnode が先に追い出されて log が書かれないように)、vnode を追い出す所から最後まで
rest() {
	cat <<EOP
i=0; while [ \$i -lt 20 ]; do ln /mnt/b/first /mnt/b/l\$i; i=\$((i + 1)); done; echo T links before \$(ls /mnt/b | wc -l)
m=\$(sysctl -n kern.maxvnodes); echo "T COUNT start"; sysctl -w kern.maxvnodes=60 > /dev/null; ls -lR /etc /dev > /dev/null 2>&1; sleep 2; sysctl -w kern.maxvnodes=\$m > /dev/null
sysctl -w vfs.wapbl.fail_flush=0 > /dev/null; echo T links after \$(ls /mnt/b | wc -l), in d \$(ls /mnt/d | wc -l)
rm -f /mnt/p/fill /mnt/p/fill2; sync; sync; rm -f /mnt/s0; echo T rm snapshot exit \$?; sync; um; fs -n -f; mt -o log; echo T links at the end \$(ls /mnt/b | wc -l), in d \$(ls /mnt/d | wc -l); um
EOP
}
run() {	# 題 空ける block 数 命令
	echo "#### $V UFS$O $1"; rm -f d.img; truncate -s 512m d.img
	{ prep $2; echo "$3"; rest; } > cmd; truncate -s 64k cmd; rm -f l
	timeout -k 5 200 qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 2 -m 1024 -kernel in/$V/netbsd -append "console=com root=ld0d rw" \
	    -drive if=none,id=k0,format=raw,file=root.raw,snapshot=on -device virtio-blk-pci,drive=k0 \
	    -drive if=none,id=k1,format=raw,file=cmd -device virtio-blk-pci,drive=k1 \
	    -drive if=none,id=k2,format=raw,file=d.img -device virtio-blk-pci,drive=k2 \
	    -display none -serial file:l -monitor none -no-reboot
	tr -d '\r' < l | sed -E 's/^\[ *[0-9.]+\] //' | grep -aE '^T |COUNT|panic|KASSERT|lost' | cut -c1-300 | uniq -c | sed "s/^/$V   /"
}
X='dd if=/dev/zero of=/mnt/e/x bs=8k seek=30 count=1 conv=notrunc 2>&1 | grep -v records | sed "s/^/T /"'
Y='dd if=/dev/zero of=/mnt/e/x bs=8k seek=2 count=1 conv=notrunc 2>&1 | grep -v records | sed "s/^/T /"'
R='rm /mnt/d/l1; echo T rm exit $?'
for O in 1 2; do
	for n in 1 2; do run "directory, $n free" $n "$R"; done
	for n in 2 3; do run "file with an indirect block, $n free" $n "$X"; done
	for n in 2 3; do run "the same, and a data block to copy, $n free" $n "$X; $Y"; done
	for n in 1 2; do run "directory, flush fails $n times" 1 "$R; sysctl -w vfs.wapbl.fail_flush=$n > /dev/null"; done
	for n in 1 2; do run "file and data block, flush fails $n times" 2 "$X; $Y; sysctl -w vfs.wapbl.fail_flush=$n > /dev/null"; done
done
exit 0
