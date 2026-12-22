#!/bin/sh
# ubuntu で走る: host.sh <版> <run|kill> <image>...
# image の名前 (<ver>-<名前>.img) が rc の t_<名前> を選ぶ。kill は rc が
# KILLME と言ってから 3 秒後に qemu を殺す。
V=$1 M=$2; shift 2
echo $V | sudo tee root/testver > /dev/null; echo $M | sudo tee root/testmode > /dev/null
for i in "$@"; do i=${i%.img}; echo ${i##*-}; done | sudo tee root/testnames > /dev/null
rm -f r.raw; truncate -s 1500M r.raw
sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F r.raw || exit 1
sudo chmod 666 r.raw
D="-drive if=virtio,format=raw,file=r.raw"
k=0
for i in "$@"; do
	case $i in
	*4k.img) k=$((k + 1)); D="$D -drive if=none,id=k$k,format=raw,file=$i -device virtio-blk-pci,drive=k$k,logical_block_size=4096,physical_block_size=4096" ;;
	*) D="$D -drive if=virtio,format=raw,discard=unmap,file=$i" ;;
	esac
done
L=c-$V-$M-${T:-a}.log; rm -f $L
qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 2 -m 2048 -kernel in/$V/netbsd \
    -append "console=com root=ld0d rw" $D -display none -serial file:$L -monitor none -no-reboot &
q=$!; n=0
while kill -0 $q 2>/dev/null && [ $n -lt ${LIM:-900} ]; do
	if [ $M = kill ] && grep -q KILLME $L 2>/dev/null; then sleep 3; kill -9 $q; break; fi
	sleep 1; n=$((n + 1))
done
kill -9 $q 2>/dev/null; wait $q 2>/dev/null
tr -d '\r' < $L | grep -aE '^T|panic|fault|KASSERT' || tail -60 $L
