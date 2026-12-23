# One named case, or a run of fuzz seeds, on a small volume.  /host/seed.img
# is made here the first time.
. /h2/lib.sh
load $H2KO
CASE=$(cat /host/case)
use() {	# mountpoint: everything a user would do with it
	( timeout 60 ls -lR $1 > /dev/null; timeout 60 find $1 -type f -exec cat {} + > /dev/null
	timeout 20 find $1 -type l -exec readlink {} + | wc -c
	timeout 20 stat $1/d/* > /dev/null; timeout 20 hammer2 -s $1 pfs-list ) 2>&1 | sort | uniq -c | sort -rn | head -${2:-12} | cut -c1-160
}
change() {
	( timeout 60 dd if=/dev/urandom of=$1/new bs=1M count=20; timeout 60 cp -r $1/d $1/d2
	timeout 60 mv $1/d/f1 $1/d/renamed; timeout 60 sh -c "echo x >> $1/d/f2"
	timeout 60 rm -rf $1/d; timeout 100 sync ) 2>&1 | sort | uniq -c | sort -rn | head -${2:-8} | cut -c1-160
}
if [ "$CASE" = seed ]; then
	truncate -s 1G /t/seed.img; newfs_hammer2 -L TEST /t/seed.img || exit 1
	l=$(losetup -f --show /t/seed.img); mnt $l@TEST || exit 1
	mkdir $M/d
	for i in $(seq 400); do head -c $((i * 37)) /dev/urandom > $M/d/f$i; done
	for i in 1 2 3; do head -c 3000000 /dev/urandom > $M/big$i; yes text | head -c 900000 > $M/text$i; done
	n=$(printf 'n%.0s' $(seq 180)); for i in $(seq 40); do echo $i > $M/d/$n$i; done
	for i in 1 2 3; do ln -s /some/where$i $M/d/s$i; done; ln -s $(printf 'l%.0s' $(seq 900)) $M/d/slong
	hammer2 -s $M snapshot $M SNAP; umnt; losetup -d $l
	cp --sparse=always /t/seed.img /host/seed.img; exit $rcall
fi
if [ "$CASE" = clone ]; then
	# A volume and a byte for byte copy of it that went its own way since.
	cp --sparse=always /host/seed.img /t/a.img; cp --sparse=always /host/seed.img /t/b.img
	a=$(losetup -f --show /t/a.img); b=$(losetup -f --show /t/b.img)
	mnt $b@TEST; echo only-in-b > $M/who; rm $M/d/f1; umnt
	mnt $a@TEST; echo only-in-a > $M/who; umnt
	mnt $a@TEST /mnt/a; mnt $b@TEST /mnt/b
	echo "a says: $(cat /mnt/a/who)   b says: $(cat /mnt/b/who)   f1 in b: $(ls /mnt/b/d/f1 2>&1)"
	echo written-to-a > /mnt/a/new; sync; echo "in b: $(cat /mnt/b/new 2>&1)"
	umnt /mnt/a; umnt /mnt/b
	for x in $a $b; do mnt $x@TEST $M ro && { echo "alone, $x: $(cat $M/who) / $(cat $M/new 2>&1)"; umnt; }; done
	rmmod hammer2 || bad rmmod; exit $rcall
fi
if [ "$CASE" = flush2 ]; then
	# Field 16 of a device's stat counts the cache flushes it was sent.
	truncate -s 2G /t/a.img; truncate -s 2G /t/b.img
	a=$(losetup -f --show /t/a.img); b=$(losetup -f --show /t/b.img)
	newfs_hammer2 -L TEST $a $b || exit 1
	mnt $a:$b@TEST || exit 1
	for i in $(seq 2500); do head -c 1000000 /dev/urandom > $M/x$i || break; [ $((i % 100)) = 0 ] && sync; done
	f() { awk '{print $5 " writes, " $16 " flushes"}' /sys/block/${1#/dev/}/stat; }
	echo "used: $(df -k $M | tail -1)"; echo "before: first $(f $a); second $(f $b)"
	for i in $(seq 50); do head -c 1000000 /dev/urandom > $M/y$i; sync -d $M/y$i; done
	echo "after 50 synced files: first $(f $a); second $(f $b)"
	umnt; rmmod hammer2; exit $rcall
fi
one() {	# craft args
	cp --sparse=always /host/seed.img /t/x.img
	python3 $H/craft.py /t/x.img "$@" || { echo "not made"; return; }
	l=$(losetup -f --show /t/x.img)
	if timeout 100 mount -t hammer2 $l@TEST $M; then
		echo "- reading"; use $M $N; echo "- changing"; change $M $N
		timeout 100 umount $M || echo "umount: $?"
	else
		echo "- the mount was refused"
	fi
	losetup -d $l
}
if [ "$CASE" = fuzz ]; then
	N=0
	for i in $(seq $(cat /host/from) $(cat /host/to)); do
		echo $i > /host/at; echo "== FUZZ $i" > /dev/kmsg
		one fuzz $i > /host/fuzz.$i 2>&1; sync -f /host
		# A complaint ends this boot, so that the next seed starts clean.
		dmesg | grep -qE 'KASAN|BUG|Oops|general protection|UBSAN|circular|blocked for' && { rmmod hammer2; exit 7; }
		timeout 60 rmmod hammer2 || exit 8; load $H2KO
	done
	exit 0
fi
# A good volume beside the bad one, to see whether it suffers.
cp --sparse=always /host/seed.img /t/good.img
g=$(losetup -f --show /t/good.img)
one $CASE
if timeout 100 mount -t hammer2 $g@TEST $M; then
	timeout 60 sh -c "echo ok > $M/after && sync -f $M" && echo "- another volume still takes writes" || echo "!! another volume, a good one, no longer takes writes"
	timeout 60 umount $M || echo "umount good: $?"
else
	echo "!! another volume, a good one, does not mount any more"
fi
timeout 60 rmmod hammer2 || echo "!! rmmod: $?"
exit 0
