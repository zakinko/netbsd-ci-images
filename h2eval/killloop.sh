#!/bin/bash
# Kill the guest while it writes, again and again on the same volume.
#   killloop.sh ENVDIR SHARE CRASHIMG OUT TIMES
e=$1 s=$2 o=$4 n=$5 h=$(dirname $0); mkdir -p $o; rc=0
$h/mkdisk.sh $3 kill.disk
for i in $(seq 0 $n); do
	echo $i > $s/epoch; echo $([ $i = $n ] && echo 10 || echo 600) > $s/secs; : > $s/console.log
	$h/qemu.sh $e $s 2400 -drive file=kill.disk,format=raw,if=virtio > $s/qemu.out 2>&1 & q=$!
	for t in $(seq 400); do
		grep -aq WRITERS-START $s/console.log && break
		kill -0 $q 2>/dev/null || break; sleep 2
	done
	if [ $i -lt $n ] && kill -0 $q 2>/dev/null; then
		sleep $((8 + RANDOM % 50)); pkill -KILL -f 'qemu-system-x86_64.*kill.disk'
	fi
	wait $q; r=$?
	echo "== round $i: $(wc -l < $s/acks) acknowledgments so far"
	grep -vE '^== ' $s/job.log | head -30; grep -vE 'did not finish' $s/qemu.out
	cp $s/console.log $o/console.$i
	grep -q CHECKED-OK $s/job.log || { echo "!! round $i: the check after the cut did not pass"; rc=1; }
	dd if=kill.disk of=k$i.img bs=1M skip=1 count=8192 conv=sparse status=none
	$e/bin/fsck_hammer2 -b k$i.img > $o/fsck.$i 2>&1 && echo "kusumi fsck ok" || { echo "!! kusumi fsck k$i"; tr '\r' '\n' < $o/fsck.$i | grep -v 'blockref (' | tail -4 | cut -c1-200; rc=1; }
	if [ $((i % 2)) = 0 ] || [ $rc != 0 ]; then
		zstd -q -T0 k$i.img -o $o/k$i.img.zst; cp $s/acks $o/k$i.acks
	fi
	truncate -s 0 k$i.img
	[ $rc = 0 ] || break
done
cp $s/keep.ref $o/; echo "last guest: $r, job.rc $(cat $s/job.rc)"; [ $r = 0 ] || rc=1; exit $rc
