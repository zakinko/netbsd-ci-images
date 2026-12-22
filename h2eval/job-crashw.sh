# vdb is a disk with the volume and an acknowledgment partition.  Check
# what the last cut left, then write until the host pulls the plug.
. /h2/lib.sh
load $H2KO
EP=$(cat /host/epoch); SECS=$(cat /host/secs)
mnt /dev/vdb1@TEST || exit 1
if [ $EP -gt 0 ]; then
	python3 $H/crashck.py $M/crash /host/acks || rcall=1
	man $M/keep /t/k; cmp_ /host/keep.ref /t/k ''
	[ $rcall = 0 ] || { umount $M; exit 1; }
else
	mkdir -p $M/crash $M/keep
	python3 -c "
import random
for i in range(400): open('$M/keep/k%d' % i, 'wb').write(random.Random(i).randbytes(20000 + i * 331))"
	sync; man $M/keep /host/keep.ref
fi
echo CHECKED-OK; echo WRITERS-START > /dev/console
( while sleep 2; do sync; done ) & s=$!
( sleep 20; timeout 600 hammer2 -s $M bulkfree $M > /dev/null 2>&1 ) &
for i in 1 2 3 4; do python3 $H/crashw.py $M/crash /dev/vdb2 /host/acks $i $SECS $EP & p[$i]=$!; done
for i in 1 2 3 4; do wait ${p[$i]} || bad "writer $i"; done
kill $s; sleep 3; umnt; exit $rcall
