#!/bin/sh
# FreeBSD か OpenBSD で走る: fbunc.sh <image>...: 落ちた fs を、fsck をせずに
# 使う。image の名前の最後の字が使い方を選ぶ。
#   u  mount -f、書く、umount
#   k  mount -f、書く、umount せずに落ちた形 (mount したまま sync して写す)
#   p  mount -f、書く、umount、その OS の fsck -p、だめなら -y
#   r  mount -r、umount
S=$(uname -s); cc -o sbraw ffs-interop/sbraw.c 2> /dev/null
st() { echo "O $S $b $1: $(./sbraw $2 | grep -oE 'clean [0-9]+|old_flags [0-9a-fx]+| flags [0-9a-fx]+' | tr '\n' ' ')"; }
mt() { mount -t $t "$@" $d /mnt > o.txt 2>&1; r=$?; echo "O $S $b mount $* exit $r"; sed "s/^/O $S $b | /" o.txt; }
for i in "$@"; do
	b=$(basename $i .img); m=${b#${b%?}}; dmesg > dm0
	if [ $S = FreeBSD ]; then d=/dev/$(mdconfig -a -t vnode -f $i); t=ufs; c=$d; else vnconfig vnd0 $i > /dev/null; d=/dev/vnd0c; t=ffs; c=/dev/rvnd0c; fi
	st before $i
	if [ $m = r ]; then mt -r; else mt; [ $r = 0 ] && umount /mnt && st "after plain mount" $i; mt -f; fi
	if [ $r = 0 ]; then
		if [ $m != r ]; then
			j=0; awk 'BEGIN { for (i = 0; i < 8192; i++) printf "other12\n" }' > o.d
			while [ $j -lt 300 ]; do cat o.d >> /mnt/old || break; j=$((j + 1)); done; echo "O $S $b wrote $j"
		fi
		sync; sleep 1; sync; [ $m = k ] && cp $i $i.k
		umount /mnt; echo "O $S $b umount exit $?"
	fi
	if [ $m = p ]; then
		sync; st "before fsck" $i; fsck_ffs -p $c > o.txt 2>&1; r=$?; echo "O $S $b fsck_ffs -p exit $r"; sed "s/^/O $S $b | /" o.txt
		[ $r = 0 ] || { fsck_ffs -y $c > o.txt 2>&1; echo "O $S $b fsck_ffs -y exit $?"; sed "s/^/O $S $b | /" o.txt; }
	fi
	sync; if [ $S = FreeBSD ]; then mdconfig -d -u ${d#/dev/}; else vnconfig -u vnd0; fi
	[ -f $i.k ] && mv $i.k $i
	st after $i; dmesg | diff dm0 - | sed -n "s/^> /O $S $b dmesg | /p"
done
