#!/bin/bash
# Record every write and flush of one run, then make what a power cut could
# have left at many points of it.
#   cutloop.sh ENVDIR SHARE CRASHIMG OUT SECONDS CUTS SEED
e=$1 s=$2 o=$4 h=$(dirname $0); mkdir -p $o cuts; rc=0
$h/mkdisk.sh $3 cut.disk; cp --sparse=always cut.disk cut.base; truncate -s 0 cut.log
echo 0 > $s/epoch; echo $5 > $s/secs
$h/qemu.sh $e $s 3000 \
	-blockdev driver=file,node-name=f0,filename=cut.disk -blockdev driver=raw,node-name=f,file=f0 \
	-blockdev driver=file,node-name=l0,filename=cut.log -blockdev driver=raw,node-name=l,file=l0 \
	-blockdev driver=blklogwrites,node-name=d,file=f,log=l,log-sector-size=512 \
	-device virtio-blk-pci,drive=d || rc=1
cat $s/job.log; cp $s/console.log $o/console.write; ls -ls cut.log
python3 $h/replay.py cut.base cut.log cuts $6 $7 2048 16777216 16779264 | tee $o/cuts.txt
cp $s/keep.ref $o/
echo "== the cuts, by kusumi's fsck"
nb=0; torn=' '
for i in cuts/r*.img; do
	$e/bin/fsck_hammer2 -b $i > fsck.out 2>&1 || { nb=$((nb + 1)); torn="$torn$(basename $i .img) "; echo "!! $i"; tr '\r' '\n' < fsck.out | grep -v 'blockref (' | tail -3 | cut -c1-200; }
done
echo "fsck: $(ls cuts/r*.img | wc -l) volumes, $nb bad"; [ $nb = 0 ] || rc=1
echo "== the cuts, by the module"
{ echo ". /host/vars"; cat $h/job-recover.sh; } > $s/job.sh; cp cuts/*.acks $s/
ls cuts/r*.img | sed 's/.*\///; s/.img//' | split -l 20 - batch.
for b in batch.??; do
	cp $b $s/list; d=
	for i in $(cat $b); do d="$d -drive file=cuts/$i.img,format=raw,if=virtio,snapshot=on"; done
	$h/qemu.sh $e $s 6000 $d > $o/qemu.$b || rc=1
	cp $s/job.log $o/job.$b; cp $s/console.log $o/console.$b
	echo "$b: $(grep -c ' on /dev/vd' $s/job.log) volumes, $(grep -c '^SAME' $s/job.log) checks same, $(grep -c '^DIFF' $s/job.log) differ"
	grep -E '^!!|LOST|^DIFF' $s/job.log | head -30; cat $o/qemu.$b
done
echo x000 > $s/list
$h/qemu.sh $e $s 1000 -drive file=cuts/x000.img,format=raw,if=virtio,snapshot=on > /dev/null
echo "control, a volume older than its promises: $(grep -c LOST $s/job.log) losses told"
grep -q LOST $s/job.log || { echo "!! the checker sees nothing"; rc=1; }
k=0
for i in cuts/r*.img; do
	n=$(basename $i .img); k=$((k + 1))
	if [ $((k % ${DFEVERY:-3})) = 0 ] || [ "${torn#* $n }" != "$torn" ]; then zstd -q -T0 $i -o $o/$n.img.zst; cp cuts/$n.acks $o/; fi
done
exit $rc
