#!/bin/sh
# ubuntu で走る: one.sh <版> <種> <log|nolog|nosnap> <段数> <切る数>: 一つの種で、記録、切る、調べる。
V=$1 S=$2 L=$3 N=$4 K=$5
q() {	# log の名前 秒 par の中身 qemu の引数...
	o=$1 t=$2; echo "$3" > par.img; truncate -s 1m par.img; shift 3; rm -f $o
	timeout $t qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp ${CPU:-2} -m 1024 -kernel in/$V/netbsd -append "console=com root=ld0d rw" \
	    -drive if=none,id=k0,format=raw,file=root.raw,snapshot=on -device virtio-blk-pci,drive=k0 \
	    -drive if=none,id=k1,format=raw,file=par.img -device virtio-blk-pci,drive=k1 "$@" \
	    -display none -serial file:$o -monitor none -no-reboot > q.err 2>&1; r=$?; [ $r = 0 ] || { echo "Q $o qemu exit $r"; head -3 q.err; }
	tr -d '\r' < $o > $o.t; mv $o.t $o
}
rm -f d.img d.log cut.img cut2.img; truncate -s 67633152 d.img; : > d.log
echo "## $V seed $S $L steps $N"
q rec.log 400 "rec $S $L $N 0 0" -blockdev driver=file,node-name=f0,filename=d.img -blockdev driver=raw,node-name=r0,file=f0 \
    -blockdev driver=file,node-name=l0,filename=d.log -blockdev driver=blklogwrites,node-name=b0,file=r0,log=l0,log-sector-size=512 -device virtio-blk-pci,drive=b0
grep -aE '^(T|E)|panic|KASSERT' rec.log; [ "${KEEP:-}" ] && cat rec.log
python3 ffs-snap/cut.py d.log cut.img $K $S || { tail -30 rec.log; exit 0; }
rm -f d.img d.log
for m in fsck mount; do
	i=0
	while [ $i -lt $K ]; do
		q $m.log 900 "$m 0 $L 0 $K $i" -drive if=none,id=k2,format=raw,file=cut.img,snapshot=on -device virtio-blk-pci,drive=k2
		grep -aE '^(C|M|D|T [^#E])|panic' $m.log
		grep -aq '^T END' $m.log && break
		j=$(grep -a '^B ' $m.log | tail -1 | cut -d' ' -f2); echo "P $m ${j:-none} died"; grep -aA14 'panic' $m.log | python3 ffs-snap/sym.py in/$V/netbsd | head -14
		[ "$j" ] || { tail -20 $m.log; break; }; i=$((j + 1))
	done
done
