#!/bin/sh
# FreeBSD か OpenBSD で走る: cleanos.sh append|new <image>...: NetBSD が
# 落とした fs を、fsck をせずに普通に mount し、書き、外す。append は前から在る
# file に足すだけ、new は file と directory を作る。
M=$1; shift
S=$(uname -s); cc -o sbraw ffs-interop/sbraw.c 2> /dev/null
for i in "$@"; do
	b=$(basename $i .img)
	if [ $S = FreeBSD ]; then d=/dev/$(mdconfig -a -t vnode -f $i); t=ufs; else vnconfig vnd0 $i > /dev/null; d=/dev/vnd0c; t=ffs; fi
	echo "O $S $b before $(./sbraw $i | grep -oE 'clean [0-9]+|flags 0x[0-9a-f]+' | tr '\n' ' ')"
	mount -t $t $d /mnt > o.txt 2>&1; r=$?; echo "O $S $b mount exit $r $(tail -1 o.txt)"
	if [ $r = 0 ]; then
		j=0; awk 'BEGIN { for (i = 0; i < 8192; i++) printf "other12\n" }' > o.d
		if [ $M = append ]; then while [ $j -lt 300 ]; do cat o.d >> /mnt/old || break; j=$((j + 1)); done
		else echo "O $S $b creating"; sync; mkdir /mnt/o; while [ $j -lt 300 ]; do cp o.d /mnt/o/$j && cp o.d /mnt/d/o$j || break; j=$((j + 1)); done; fi
		sync; umount /mnt; echo "O $S $b $M $j, umount $?"
	fi
	sync; echo "O $S $b after $(./sbraw $i | grep -oE 'clean [0-9]+|flags 0x[0-9a-f]+' | tr '\n' ' ')"
	if [ $S = FreeBSD ]; then mdconfig -d -u ${d#/dev/}; else vnconfig -u vnd0; fi
done
