#!/bin/sh
# ubuntu で走る: host.sh <ctl|v1> <clean|kill|check|...> <image|nbd:image>...
# root/ に daily の base と etc と rc を置いた上で、ld1.. に image を付けて
# in/<ver>/netbsd を起動する。kill は rc が KILLME と言ってから qemu を殺す。
V=$1 M=$2; shift 2
sudo sh -c "echo $V > root/testver; echo $M > root/testmode"
# suj* の試験は image の名前 (<ver>-<組>-<名前>.img) で何をするかを決める
for i in "$@"; do i=${i%.img}; echo ${i##*-}; done | sudo tee root/testnames > /dev/null
rm -f r.raw; truncate -s 1500M r.raw
sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F r.raw || exit 1
sudo chmod 666 r.raw
D="-drive if=virtio,format=raw,file=r.raw"
# nbd:<image> は nbdkit の log filter を通し、要求の順を <image>.wlog に残す
N=0
for i in "$@"; do
	case $i in
	nbd:*)
		i=${i#nbd:}; N=$((N + 1)); rm -f $i.wlog nbd$N.sock
		nbdkit -U $PWD/nbd$N.sock -P $PWD/nbd$N.pid --filter=log file file=$i logfile=$PWD/$i.wlog || exit 1
		D="$D -drive if=virtio,format=raw,file=nbd:unix:$PWD/nbd$N.sock" ;;
	*)	D="$D -drive if=virtio,format=raw,file=$i" ;;
	esac
done
L=c-$V-$M.log; rm -f $L
qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 2 -m 2048 -kernel in/$V/${K:-netbsd} \
    -append "console=com root=ld0d rw" $D -display none -serial file:$L -monitor none -no-reboot &
q=$!
n=0
while kill -0 $q 2>/dev/null && [ $n -lt 600 ]; do
	if { [ $M = kill ] || [ $M = sujk ]; } && grep -q KILLME $L 2>/dev/null; then sleep 3; kill -9 $q; break; fi
	sleep 1; n=$((n + 1))
done
kill -9 $q 2>/dev/null; wait $q 2>/dev/null
while [ $N -gt 0 ]; do kill $(cat nbd$N.pid) 2>/dev/null; rm -f nbd$N.pid nbd$N.sock; N=$((N - 1)); done
tr -d '\r' < $L | grep -E '^T' || tail -60 $L
