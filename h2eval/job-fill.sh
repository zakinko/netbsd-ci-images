# vdb an empty 4G volume made on DragonFly.  Fill it, look, free, fill again.
. /h2/lib.sh
load $H2KO
mnt /dev/vdb@TEST || exit 1
mkdir $M/f /t/l
for i in 1 2 3 4; do python3 $H/fill.py $M/f $i A /t/l & done; wait %1 %2 %3 %4
df -k $M | tail -1
timeout 300 sync; echo "sync $?"
python3 $H/fillck.py $M/f /t/l || rcall=1
note "remount while full"
umnt || exit 1; mnt /dev/vdb@TEST || exit 1
python3 $H/fillck.py $M/f /t/l || rcall=1
note "remove while full"
ls $M/f | awk 'NR % 2 || /^A1/' > /t/l/gone
try() { (cd /mnt/h2/f && xargs rm -f < /t/l/gone) 2>&1 | sed "s/'.*':/FILE:/" | sort | uniq -c
	echo "$1: $(cd /mnt/h2/f && ls | grep -cxFf /t/l/gone) of $(wc -l < /t/l/gone) still there"; }
try "rm while full"
[ $(cd /mnt/h2/f && ls | grep -cxFf /t/l/gone) = 0 ] || {
	bad "rm while full"
	# DragonFly lets a full volume be emptied.  See what does here.
	x=$(head -1 /t/l/gone)
	truncate -s 0 $M/f/$x; echo "truncate: $?"
	umnt; mnt /dev/vdb@TEST || exit 1
	try "after a remount"
	timeout 1200 hammer2 -s $M bulkfree $M > /dev/null 2>&1; echo "bulkfree: $?"
	try "after bulkfree"
	hammer2 -s $M emergency-mode-enable $M; echo "emergency mode: $?"
	try "in emergency mode"
	hammer2 -s $M emergency-mode-disable $M
}
sync; timeout 1200 hammer2 -s $M bulkfree $M > /dev/null 2>&1 || bad bulkfree
timeout 1200 hammer2 -s $M bulkfree $M > /dev/null 2>&1 || bad bulkfree
df -k $M | tail -1
note "fill again"
python3 $H/fill.py $M/f 5 B /t/l; python3 $H/fill.py $M/f 6 B /t/l
python3 $H/fillck.py $M/f /t/l || rcall=1
umnt || exit 1; mnt /dev/vdb@TEST || exit 1
python3 $H/fillck.py $M/f /t/l || rcall=1
note "space that only bulkfree can give back"
truncate -s 2G /t/c.img; l=$(losetup -f --show /t/c.img); newfs_hammer2 -L TEST $l > /dev/null 2>&1; mnt $l@TEST /mnt/c && {
	i=0; while [ $i -lt 400 ] && head -c 20000000 /dev/urandom 2>/dev/null > /mnt/c/same; do sync; i=$((i + 1)); done
	echo "one file of 20M written over $i times: $(df -k /mnt/c | tail -1)"
	rm /mnt/c/same; echo "rm: $?"
	for i in 1 2 3; do hammer2 -s /mnt/c bulkfree /mnt/c > /dev/null 2>&1; echo "bulkfree: $?, $(df -k /mnt/c | tail -1)"; done
	rm /mnt/c/same; echo "rm: $?"; echo x > /mnt/c/new; echo "write: $?"; umnt /mnt/c; }
losetup -d $l; rm -f /t/c.img
man $M /host/lx.fill; umnt; rmmod hammer2 || bad rmmod
exit $rcall
