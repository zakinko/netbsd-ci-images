#!/bin/sh
# FreeBSD、OpenBSD、DragonFly で走る: otherlog.sh <image>...: NetBSD が log 付きで
# 使っていて落ちた fs を使う。名前の最後の字が使い方を選ぶ。
#   w  普通に mount、file に足し、新しい file を作り、umount
#   k  w と同じで、umount せずに落ちた形
#   e  rw で mount、何も書かず umount
#   r  ro で mount、umount
#   z  mount -f、書く、umount
#   f  mount せずに、その OS の fsck_ffs -p、だめなら -y
S=$(uname -s); cc -o sbraw ffs-interop/sbraw.c 2> /dev/null
st() { echo "O $S $b $1: $(./sbraw $2)"; }
for i in "$@"; do
	b=$(basename $i .img); m=${b#${b%?}}; o=
	if [ $S = FreeBSD ]; then d=/dev/$(mdconfig -a -t vnode -f $i); t=ufs; c=$d; elif [ $S = DragonFly ]; then kldload vn 2> /dev/null; vnconfig -c vn0 $i > /dev/null; d=/dev/vn0; t=ufs; c=$d; else vnconfig vnd0 $i > /dev/null; d=/dev/vnd0c; t=ffs; c=/dev/rvnd0c; fi
	st before $i; [ $m = r ] && o=-r
	if [ $m = f ]; then
		[ $S = DragonFly ] && fsck_ffs() { fsck "$@"; }
		fsck_ffs -p $c > o.txt 2>&1; r=$?; echo "O $S $b fsck_ffs -p exit $r"; sed "s/^/O $S $b | /" o.txt
		[ $r = 0 ] && ! grep -q 'clean' o.txt || { fsck_ffs -f -y $c > o.txt 2>&1; echo "O $S $b fsck_ffs -f -y exit $?"; head -30 o.txt | sed "s/^/O $S $b | /"; }
	else
		[ $m = z ] && o=-f
		mount -t $t $o $d /mnt > o.txt 2>&1; r=$?; echo "O $S $b mount $o exit $r $(tail -1 o.txt)"
		if [ $r = 0 ]; then
			if [ $m = w ] || [ $m = k ] || [ $m = z ]; then
				j=0; awk 'BEGIN { for (i = 0; i < 8192; i++) printf "other12\n" }' > o.d; mkdir /mnt/o /mnt/o2
				while [ $j -lt 300 ]; do cat o.d >> /mnt/old || break; j=$((j + 1)); done
				j=0; while [ $j -lt 300 ]; do echo "o $j" > /mnt/o/$j && echo "o $j" > /mnt/o2/$j || break; j=$((j + 1)); done; echo "O $S $b wrote $j"
			fi
			sync; sleep 1; sync; [ $m = k ] && cp $i $i.k
			umount /mnt; echo "O $S $b umount exit $?"
		fi
	fi
	sync; if [ $S = FreeBSD ]; then mdconfig -d -u ${d#/dev/}; elif [ $S = DragonFly ]; then vnconfig -u vn0; else vnconfig -u vnd0; fi
	[ -f $i.k ] && mv $i.k $i
	st after $i
done
