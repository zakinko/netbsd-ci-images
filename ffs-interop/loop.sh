#!/bin/sh
# ubuntu で走る: loop.sh <回数> [版]: 落とす時機を変えて、同じ disk を使い続ける。
# 四回に一回は ctl (控えを書かない kernel) で動かす。版を言えばそれだけで動かす。
S=${S:-s1 s2 be sn dt sw ro sy um}; mkdir -p l; for n in $S; do truncate -s 128m l/$n.img; done
echo ctl | sudo tee root/testver > /dev/null; echo loop | sudo tee root/testmode > /dev/null; echo $S | sudo tee root/testnames > /dev/null
truncate -s 1500M loop.raw; sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F loop.raw || exit 1; sudo chmod 666 loop.raw
i=0; : > loop.log
while [ $i -lt $1 ]; do
	V=v2; [ $((i % 4)) = 2 ] && V=ctl; V=${2:-$V}
	echo "$V $i" > par.img; truncate -s 1m par.img
	D="-drive if=none,id=k0,format=raw,file=loop.raw,snapshot=on -device virtio-blk-pci,drive=k0 -drive if=none,id=k1,format=raw,file=par.img -device virtio-blk-pci,drive=k1"; k=1
	for n in $S; do k=$((k + 1)); D="$D -drive if=none,id=k$k,format=raw,file=l/$n.img -device virtio-blk-pci,drive=k$k"; done
	: > one.log
	qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 2 -m 2048 -kernel in/$V/netbsd -append "console=com root=ld0d rw" $D -display none -serial file:one.log -monitor none -no-reboot &
	q=$!; n=0; until grep -aq KILLME one.log || [ $n -gt 900 ] || ! kill -0 $q 2> /dev/null; do sleep 0.1; n=$((n + 1)); done
	grep -aq KILLME one.log || { echo "NO KILLME at $i"; tail -40 one.log; }
	w=$(awk -v s=$i 'BEGIN { srand(s * 7919 + 1 + '${R:-0}'); printf "%.2f", rand() * ((s % 2) ? 1 : 6) }'); sleep $w
	kill -9 $q; wait $q 2> /dev/null
	{ echo "## $i $V killed after $w"; tr -d '\r' < one.log; } >> loop.log
	i=$((i + 1))
done
g() { grep -ac "$1" loop.log; }
echo "SUM boots $i, mounts $(g '^L .* mount exit'), failed $(grep -a '^L .* mount exit' loop.log | grep -vc 'mount exit 0')"
echo "SUM kernel replays by v2 $(g '^L v2 .* mount .*replay'), by ctl $(g '^L ctl .* mount .*replay'); fsck replays by v2 $(g '^L v2 .* fsck exit .*replaying'); fsck -p by v2 $(g '^L v2 .* fsck-p')"
echo "SUM called another system $(grep -aic 'another system' loop.log)"; grep -ai 'another system' loop.log | head -20
echo "SUM full checks $(g '^L .* full '), not clean $(grep -a '^L .* full ' loop.log | grep -vc 'full exit 0')"
grep -aE '^L .* (mount|full) exit' loop.log | grep -avE 'exit 0' | head -30; grep -aE 'panic|KASSERT|fault' loop.log | head; exit 0
