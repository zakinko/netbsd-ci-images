#!/bin/sh
# job.sh make|ref BLOCKDEV RAWDEV KIND OUTDIR NEWFSARGS...
# make は newfs から作り、ref は read-only で mount して list.sh を取る。
M=$1; B=$2; R=$3; K=$4; O=$5; shift 5
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$O" /mnt
say() { echo "T $*"; }
if [ $M = ref ]; then
	mount -t lfs -r $B /mnt; r=$?; say ref mount exit $r
	[ $r = 0 ] || exit 1
	sh $HERE/list.sh /mnt > $O/list 2> $O/list.err; say ref list $? $(wc -l < $O/list) lines, $(wc -l < $O/list.err) errors
	head -3 $O/list.err
	umount /mnt; say ref umount $?
	exit 0
fi
. $HERE/watch.sh
rt() {
	# 他の OS で書いた image: fsck、全読み、書き足し、fsck
	fsck_lfs -n -f $R > $O/fsck1 2>&1; say fsck1 exit $?; grep -vE '^\*\*|^$' $O/fsck1 | head -8
	mount -t lfs -r $B /mnt; say mount1 exit $?
	sh $HERE/list.sh /mnt > $O/list1 2> $O/list1.err; say list1 $(wc -l < $O/list1) lines, $(wc -l < $O/list1.err) errors
	umount /mnt
	mount -t lfs ${MNTOPT:-} $B /mnt; r=$?; say mount2 exit $r; [ $r = 0 ] || exit 1
	ps -axo command | grep lfs_cleanerd | grep -v grep
	watch
	find /mnt -type f | sort | awk 'NR % 3 == 0' | while read -r f; do rm "$f"; done
	find /mnt -type f | sort | awk 'NR % 3 == 1' | while read -r f; do [ -z "${VERB:-}" ] || ls -ld "$f" | cut -c1-120; echo from NetBSD >> "$f"; done
	mkdir /mnt/nb
	DEPTH=10 MANY=400 FARSEEK=20 BIGSIZES=2000003 sh $HERE/content.sh /mnt/nb > $O/content.err 2>&1; say content $? $(wc -l < $O/content.err) lines; head -3 $O/content.err
	df -k /mnt | tail -1
	umount /mnt; say umount $?; kill $W
	fsck_lfs -n -f $R > $O/fsck 2>&1; say fsck exit $?; grep -vE '^\*\*|^$' $O/fsck | head -8
	exit 0
}
if [ $K = cp ]; then	# 対照: 同じ中身を NetBSD の volume に写してから rt と同じ事をする
	mount -t lfs -r $B /mnt; mkdir /var/c; (cd /mnt; find . -print | pax -rw -pe /var/c) 2>&1 | head -3; umount /mnt
	newfs_lfs -F "$@" $R > $O/newfs 2>&1; mount -t lfs $B /mnt; say cp mount $?
	(cd /var/c; find . -type d) | while read -r d; do mkdir -p "/mnt/$d"; done
	(cd /var/c; find . -type f) | while read -r f; do
		dd if="/var/c/$f" of="/mnt/$f" bs=4096 conv=sparse 2> /dev/null
		dd if=/dev/null of="/mnt/$f" bs=1 seek=$(stat -f %z "/var/c/$f") 2> /dev/null; done
	umount /mnt; say cp umount $?; rt
fi
[ $K = fragn ] && { K=frag; MNTOPT='-o -n'; }	# 書き足しも cleaner 無しで
if [ $K = frag ]; then	# 対照: NetBSD だけで、すき間の多い volume を作る
	newfs_lfs -F "$@" $R > $O/newfs 2>&1; mount -t lfs -o -n $B /mnt || mount -t lfs $B /mnt; say frag mount $?
	i=0; while [ $i -lt 150 ]; do dd if=/dev/zero bs=$((3000 + i * 40)) count=50 2>/dev/null | tr '\0' x > /mnt/f$i; [ $((i % 10)) != 9 ] || sync; i=$((i + 1)); done
	i=0; while [ $i -lt 150 ]; do [ $((i % 3)) = 0 ] || rm /mnt/f$i; i=$((i + 1)); done
	umount /mnt; say frag umount $?; rt
fi
if [ $K = starves ]; then	# 同じ volume の file に少しずつ書き足す
	newfs_lfs -F "$@" $R > $O/newfs 2>&1; mount -t lfs -o -n $B /mnt; say starve mount $?
	i=0; while [ $i -lt 4000 ]; do dd if=/dev/zero of=/mnt/s$i bs=8k count=1 2>/dev/null || break; i=$((i + 1)); done; sync; say made $i
	i=0; while [ $i -lt 4000 ]; do [ $((i % 4)) = 0 ] || rm -f /mnt/s$i; i=$((i + 1)); done; sync; df -k /mnt | tail -1
	n=0; while [ $n -lt 6 ]; do i=0; while [ $i -lt 4000 ]; do echo from NetBSD >> /mnt/s$i; i=$((i + 4)); done; say wrote $n; n=$((n + 1)); done
	umount /mnt; say umount $?; fsck_lfs -n -f $R > $O/fsck 2>&1; say fsck exit $?; exit 0
fi
[ $K = starvec ] && K=starve || NOCL='-o -n'
if [ $K = starve ]; then	# どの segment にも少しずつ残る volume に、cleaner 無しで大きい物を書く
	newfs_lfs -F "$@" $R > $O/newfs 2>&1; mount -t lfs ${NOCL:-} $B /mnt; say starve mount $?
	i=0; while [ $i -lt 4000 ]; do dd if=/dev/zero of=/mnt/s$i bs=8k count=1 2>/dev/null || break; i=$((i + 1)); done; sync; say made $i
	i=0; while [ $i -lt 4000 ]; do [ $((i % 4)) = 0 ] || rm -f /mnt/s$i; i=$((i + 1)); done; sync; df -k /mnt | tail -1; WT=40; watch
	i=0; while [ $i -lt 20 ]; do dd if=/dev/zero of=/mnt/b$i bs=64k count=16 2>&1 | grep -v records; say wrote $i; i=$((i + 1)); done
	umount /mnt; say umount $?; kill $W; fsck_lfs -n -f $R > $O/fsck 2>&1; say fsck exit $?; exit 0
fi
if [ $K = append ]; then	# 終わりに穴の在る file に書き足す。引数が在れば NetBSD で作る所から
	if [ $# -gt 0 ]; then newfs_lfs -F "$@" $R > $O/newfs 2>&1; mount -t lfs $B /mnt; mkdir /mnt/holes; for i in 100 512 5000 8192 40000 477240 477184 10061288; do echo "make $i"
		dd if=/dev/null of=/mnt/holes/a$i bs=1 seek=$i 2>/dev/null; dd if=/dev/null of=/mnt/holes/c$i bs=1 seek=20000000 2>/dev/null; echo 20000000; dd if=/dev/null of=/mnt/holes/c$i bs=1 seek=$i 2>/dev/null; done; umount /mnt; fi
	fsck_lfs -n -f $R > $O/fsck1 2>&1; say fsck1 exit $?
	mount -t lfs $B /mnt; say mount $?
	for f in $(cd /mnt/holes; ls | sort -k1.1,1.1 -k1.2n); do echo "append $f $(ls -ls /mnt/holes/$f | awk '{print $1,$6}')"; echo from NetBSD >> /mnt/holes/$f; done
	umount /mnt; say umount $?; mount -t lfs -r $B /mnt; for f in /mnt/holes/*; do [ "$(tail -c 12 $f)" = "from NetBSD" ] || say WRONG $f; done; umount /mnt
	fsck_lfs -n -f $R > $O/fsck 2>&1; say fsck exit $?; grep -vE '^\*\*|^$' $O/fsck | head -8; exit 0
fi
if [ $K = mkcrash ]; then	# NetBSD だけで書いて電源を落とす。nofsck の対照
	newfs_lfs -F "$@" $R > $O/newfs 2>&1; mount -t lfs $B /mnt; mkdir /mnt/torn; i=0
	while [ $i -lt 20 ]; do dd if=/dev/zero of=/mnt/torn/$i bs=3000 count=$i 2>/dev/null; i=$((i + 1)); done; sync; sleep 1; sync; sleep 1
	echo "T CRASHNOW"; sleep 600
fi
if [ $K = nofsck ]; then	# 電源の落ちた後の volume を fsck しないで使う
	if [ "${1:-}" = after ]; then fsck_lfs -y -f $R > $O/fsck0 2>&1; say fsck -y exit $?; grep -vE '^\*\*|^$' $O/fsck0 | head -8; rt; fi
	mount -t lfs $B /mnt; r=$?; say nofsck mount $r; [ $r = 0 ] || exit 1
	sh $HERE/list.sh /mnt > $O/list0 2> $O/list0.err; say list0 $(wc -l < $O/list0) lines, $(wc -l < $O/list0.err) errors
	mkdir /mnt/nb; i=0; while [ $i -lt 40 ]; do dd if=/dev/zero of=/mnt/nb/$i bs=8k count=$i 2>/dev/null; i=$((i + 1)); [ $((i % 8)) != 0 ] || sync; done; sync; sleep 2
	if [ "${1:-}" = crash ]; then echo "T CRASHNOW"; sleep 600; fi
	sh $HERE/list.sh /mnt > $O/list1 2>&1; umount /mnt; say umount $?
	fsck_lfs -n -f $R > $O/fsck 2>&1; say fsck exit $?; grep -vE '^\*\*|^$' $O/fsck | head -8
	mount -t lfs -r $B /mnt; say mount again $?; sh $HERE/list.sh /mnt > $O/list2 2>&1; cmp $O/list1 $O/list2 && say same after; exit 0
fi
if [ $K = busy1 ]; then	# directory を読む者の横で、作っては sync し、電源を落とす
	newfs_lfs -F "$@" $R > $O/newfs 2>&1; mount -t lfs $B /mnt; mkdir /mnt/d; for i in $(jot 3000); do : > /mnt/d/f$i; done; sync
	for j in 1 2 3; do (while :; do find /mnt/d -name x$j; done) & done
	(i=0; while :; do i=$((i + 1)); : > /mnt/d/n$i; sync; echo "T busy synced $i"; done) &
	sleep 25; echo "T CRASHNOW"; sleep 600
fi
if [ $K = busy2 ]; then
	mount -t lfs -r $B /mnt; m=$(ls /mnt/d | sed -n 's/^n//p' | sort -n | tail -1); n=$(ls /mnt/d | grep -c '^n'); say busy last $m of $n; exit 0
fi
if [ $K = power1 ]; then	# cleaner が動いている間に電源を落とす。sync した物は残っていなければならない
	newfs_lfs -F "$@" $R > $O/newfs 2>&1; mount -t lfs $B /mnt; say power mount $?
	for i in $(jot 4000); do echo $i | dd of=/mnt/s$i bs=8k conv=sync 2>/dev/null; done; sync
	for i in $(jot 4000); do [ $((i % 4)) = 0 ] || rm /mnt/s$i; done; sync; sync; say power synced
	(while :; do for i in $(jot 9); do dd if=/dev/zero of=/mnt/b$i bs=64k count=16 2>/dev/null; mkdir /mnt/d$i; mv /mnt/b$i /mnt/d$i/b; done; rm -r /mnt/d*; done) &
	sleep $(($(date +%s) % 7 + 1)); sysctl vfs.lfs.stats.segs_reclaimed
	echo "T CRASHNOW"; sleep 600
fi
powck() {	# sync した時の中身か。違う物は名前と、中身の頭を出す
	bad=0; for i in $(jot 4000); do
		if [ $((i % 4)) != 0 ]; then [ ! -e /mnt/s$i ] || { bad=$((bad + 1)); say power $1 s$i is back; }
		else c=$(dd if=/mnt/s$i bs=8k 2>/dev/null | tr -d '\0' | head -c 40 | tr -dc '0-9a-zA-Z'); [ "$c" = $i ] || { bad=$((bad + 1)); say power $1 "s$i has '$c'" $(ls -li /mnt/s$i 2>&1); }; fi
	done; say power $1 $bad wrong
}
if [ $K = powerf ]; then	# 同じ物を、fsck してから mount する
	fsck_lfs -y -f $R > $O/fsck 2>&1; say power fsck -y $?; fsck_lfs -n -f $R > $O/fsck 2>&1; say power fsck again $?
	mount -t lfs $B /mnt; r=$?; say power mount after fsck $r; [ $r = 0 ] || exit 1; powck fsck; umount /mnt; exit 0
fi
[ $K = powern ] && { sysctl -w vfs.lfs.rfw=0; K=power2; }
if [ $K = power2 ]; then	# その volume を fsck しないで mount し、確かめ、書いて、fsck する
	for s in "" $FSCKOPT; do fsck_lfs -n -f $s $R > $O/fsck 2>&1; say power fsck $s before $?; grep -vE '^\*\*|^$|^FIX' $O/fsck | head -8; done
	mount -t lfs -r $B /mnt; r=$?; say power mount -r $r; [ $r != 0 ] || { powck ro; umount /mnt; }
	mount -t lfs $B /mnt; r=$?; say power mount again $r; [ $r = 0 ] || exit 1; powck rw
	for i in $(jot 5); do dd if=/dev/zero of=/mnt/z$i bs=64k count=16 2>/dev/null; done; sync; umount /mnt; say power umount $?; mount -t lfs -r $B /mnt; powck after; umount /mnt
	fsck_lfs -n -f $R > $O/fsck 2>&1; say power fsck exit $?; grep -vE '^\*\*|^$|^FIX' $O/fsck | head -8; exit 0
fi
[ $K = rtn ] && { MNTOPT="-o -n"; rt; }
[ $K = rt ] && rt
[ $K = rtv ] && { VERB=1; rt; }
newfs_lfs -F "$@" $R > $O/newfs 2>&1; say newfs exit $?
tail -4 $O/newfs
mount -t lfs $B /mnt; r=$?; say mount exit $r
[ $r = 0 ] || exit 1
if [ $K = rw ]; then	# 対照: NetBSD だけで作り、mount し直して rt と同じ事をする
	mkdir /mnt/a; sh $HERE/content.sh /mnt/a > $O/content0.err 2>&1; say content0 $?; umount /mnt; say umount0 $?; rt
fi
case $K in
churn)
	# 満杯近くまで書いては消し、cleaner に segment を回させる
	n=0
	while [ $n -lt ${ROUNDS:-14} ]; do
		mkdir /mnt/r$n; i=0
		while [ $i -lt 40 ]; do
			dd if=/dev/zero bs=4096 count=80 2>/dev/null | openssl enc -aes-128-ctr -nosalt \
			    -K 000102030405060708090a0b0c0d0e0f -iv $(printf %032x $((n * 100 + i))) > /mnt/r$n/f$i 2>> $O/churn.err
			i=$((i + 1))
		done
		sync; sleep 1
		i=0; while [ $i -lt 40 ]; do [ $((i % 8)) = 0 ] || rm /mnt/r$n/f$i; i=$((i + 1)); done
		sync; sleep 2; n=$((n + 1))
	done
	say churn errors $(wc -l < $O/churn.err); head -2 $O/churn.err
	sleep 5; df -k /mnt | tail -1
	;;
fullmk)	# 満杯にしてから、inode の表も伸ばせなくなるまで作り続ける
	i=0; while [ $i -lt 60 ]; do dd if=/dev/zero of=/mnt/fill$i bs=65536 count=16 2>/dev/null || break; i=$((i + 1)); done
	say filled $i; sync; df -k /mnt | tail -1
	i=0; bad=0
	while [ $i -lt 6000 ] && [ $bad -lt 40 ]; do
		mkdir /mnt/d$i 2>> $O/mk.err || bad=$((bad + 1)); (: > /mnt/f$i) 2>> $O/mk.err || bad=$((bad + 1))
		ln -s x /mnt/l$i 2>> $O/mk.err; mkfifo /mnt/p$i 2>> $O/mk.err; i=$((i + 1))
	done
	say made $i, $bad failed; sort $O/mk.err | sed 's/.*: //' | uniq -c
	;;
sparse)	# page より小さい穴の在る file と、その間の、後で消す file
	for i in $(jot 150); do
		p=0; while [ $p -lt 8 ]; do echo $i $p | dd of=/mnt/h$i bs=1024 seek=$((p * 4)) conv=sync,notrunc 2>> $O/sparse.err; p=$((p + 1)); done
		dd if=/dev/zero of=/mnt/f$i bs=8k count=5 2>> $O/sparse.err
	done
	sync; ls -ls /mnt | head -4
	;;
big)	# 32 bit に収まらない大きさ。中身は末尾と継ぎ目だけ
	for g in 2 4 5 30 ${BIGG:-}; do
		echo "around $g GB" | dd of=/mnt/g$g bs=1 seek=$((g * 1073741824 - 7)) conv=notrunc 2>> $O/content.err; say big $g $?
	done
	;;
*)	sh $HERE/content.sh /mnt > $O/content.err 2>&1; say content $? $(wc -l < $O/content.err) lines; head -5 $O/content.err ;;
esac
sysctl vfs.lfs 2>/dev/null | grep -E 'stats' > $O/stats
grep -E 'segs_reclaimed|cleanblocks|segsused|ncheckpoints' $O/stats
ps -axo command | grep -E 'lfs_clean' | grep -v grep
if [ $K = crash ]; then
	sync; sleep 2; sync; sleep 2
	(i=0; while :; do mkdir /mnt/late$i; dd if=/dev/zero of=/mnt/late$i/f bs=8192 count=30 2>/dev/null
	    [ $((i % 7)) = 6 ] && mv /mnt/late$((i - 1)) /mnt/moved$i; i=$((i + 1)); done) &
	sleep 7
	echo "T CRASHNOW"
	sleep 600
fi
umount /mnt; say umount $?
fsck_lfs -n -f $R > $O/fsck 2>&1; say fsck exit $?; grep -vE '^\*\*|^$' $O/fsck | head -8
dumplfs $R > $O/dumplfs 2>&1
