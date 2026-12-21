#!/bin/sh
# ubuntu で走る: host.sh <ctl|v1> <clean|kill|check> <image>...
# root/ に daily の base と etc と rc を置いた上で、ld1.. に image を付けて
# in/<ver>/netbsd を起動する。kill は rc が KILLME と言ってから qemu を殺す。
V=$1 M=$2; shift 2
sudo sh -c "echo $V > root/testver; echo $M > root/testmode"
rm -f r.raw; truncate -s 1500M r.raw
sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F r.raw || exit 1
sudo chmod 666 r.raw
D="-drive if=virtio,format=raw,file=r.raw"
for i in "$@"; do D="$D -drive if=virtio,format=raw,file=$i"; done
L=c-$V-$M.log; rm -f $L
qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 2 -m 2048 -kernel in/$V/${K:-netbsd} \
    -append "console=com root=ld0d rw" $D -display none -serial file:$L -monitor none -no-reboot &
q=$!
n=0
while kill -0 $q 2>/dev/null && [ $n -lt 600 ]; do
	if [ $M = kill ] && grep -q KILLME $L 2>/dev/null; then sleep 3; kill -9 $q; break; fi
	sleep 1; n=$((n + 1))
done
kill -9 $q 2>/dev/null; wait $q 2>/dev/null
tr -d '\r' < $L | grep -E '^T' || tail -60 $L
