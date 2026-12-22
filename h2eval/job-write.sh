# vdb the base image, writable; vdc scratch for the reference.
. /h2/lib.sh
SEED=$(cat /host/seed)
load $H2KO
mkfs.ext4 -q /dev/vdc && mount /dev/vdc /ref || exit 1
note "the tool against itself on ext4"
python3 $H/ops.py /ref/c1 /ref/c2 $SEED 1500 || bad "ops.py is wrong"
mnt /dev/vdb@TEST || exit 1
note "same operations on hammer2 and ext4, with syncs and a snapshot beside them"
mkdir $M/ops /ref/ops
( while [ ! -f /t/stop ]; do sleep 3; sync; done ) & sy=$!
for i in 1 2 3 4; do python3 $H/ops.py $M/ops/w$i /ref/ops/w$i $((SEED * 10 + i)) ${OPS:-2500} & p[$i]=$!; done
sleep 15; hammer2 -s $M snapshot $M LSNAP || bad "snapshot"
for i in 1 2 3 4; do wait ${p[$i]} || bad "ops $i"; done
man $M/ops /t/a; man /ref/ops /t/r; cmp_ /t/r /t/a type,mode,nlink,size,data
echo 3 > /proc/sys/vm/drop_caches
man $M/ops /t/b; cmp_ /t/r /t/b type,mode,nlink,size,data
note fsx
for s in 1 2 3; do
	timeout 1200 fsx -q -N ${FSXN:-15000} -l 3000000 -S $((SEED * 10 + s)) $M/fsx.$s > /t/fsx.$s 2>&1 && echo "fsx $s ok: $(tail -1 /t/fsx.$s)" ||
	{ bad "fsx $s: $?"; tail -60 /t/fsx.$s > /host/fsx.$s; grep -avE '^[0-9]+\(' /t/fsx.$s | head -15 | cut -c1-200; }
done
note fsstress
mkdir $M/fss; timeout 1800 fsstress -d $M/fss -n ${FSSN:-5000} -p 6 -s $SEED > /t/fss 2>&1 && echo "fsstress ok" || { bad "fsstress $?"; tail -5 /t/fss; }
touch /t/stop; wait $sy
note "before and after a remount"
man $M /t/pre; umnt || exit 1; mnt /dev/vdb@TEST || exit 1
man $M /host/lx.after; cmp_ /t/pre /host/lx.after
OURS=ops,fsx.1,fsx.2,fsx.3,fss,fsx.1.fsxgood,fsx.2.fsxgood,fsx.3.fsxgood,fsx.1.fsxlog,fsx.2.fsxlog,fsx.3.fsxlog
echo "-- files from DragonFly that nobody touched"
python3 $H/manifest.py diff /host/df.TEST /host/lx.after '' $OURS || rcall=1
note "remove a third, bulkfree twice, write again"
rm -rf /mnt/h2/ops/w1 /ref/ops/w1 /mnt/h2/fss
sync; df -k $M | tail -1
timeout 1200 hammer2 -s $M bulkfree $M > /t/bf 2>&1 || { bad bulkfree; tail -5 /t/bf; }
timeout 1200 hammer2 -s $M bulkfree $M > /t/bf 2>&1 || bad bulkfree
df -k $M | tail -1
python3 $H/ops.py $M/ops/w9 /ref/ops/w9 $((SEED * 10 + 9)) ${OPS:-2500} || bad "ops 9"
umnt; mnt /dev/vdb@TEST || exit 1
man $M/ops /t/c; man /ref/ops /t/r; cmp_ /t/r /t/c type,mode,nlink,size,data
man $M /host/lx.final; umnt
note "the snapshots"
mnt /dev/vdb@SNAP1 && { man $M /host/lx.SNAP1w; umnt; cmp_ /host/df.SNAP1 /host/lx.SNAP1w; }
mnt /dev/vdb@LSNAP && { man $M /host/lx.LSNAP; umnt; }
python3 $H/manifest.py diff /host/df.TEST /host/lx.LSNAP '' $OURS || rcall=1
rmmod hammer2 || bad rmmod
exit $rcall
