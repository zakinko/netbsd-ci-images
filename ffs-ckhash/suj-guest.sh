#!/bin/sh
# Runs inside the guest as root: suj-guest.sh <label>
# For each FreeBSD SU+J image in /root/p/suj/in: mount it read-only, then
# read/write, write to it, and copy the backing file while it is still
# mounted (what a crash leaves), then unmount (what a clean unmount leaves).
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
case $(sysctl -n kern.rawpartition) in 2) P=c ;; *) P=d ;; esac
L=$1; O=/root/p/suj/$L; T=/root/p/suj/log; mkdir -p $O
for g in /root/p/suj/in/*.img.gz; do
	b=$(basename $g .img.gz); i=$O/$b.img
	gunzip -c $g > $i
	vnconfig vnd0 $i || exit 1
	fsck_ffs -n -f -d /dev/rvnd0$P > $T 2>&1; echo "S $L $b pristine netbsd fsck -fn exit $? $(grep -vE '^\*\*|files,|^$|^clean' $T | head -6 | tr '\n' ';')"
	mount -o ro /dev/vnd0$P /mnt > $T 2>&1; echo "S $L $b ro mount exit $? $(tail -1 $T)"
	[ -f /mnt/seed/f1 ] && echo "S $L $b seed $(cksum < /mnt/seed/f1)"
	umount /mnt 2>/dev/null
	mount -o rw /dev/vnd0$P /mnt > $T 2>&1; r=$?; echo "S $L $b rw mount exit $r $(tail -1 $T)"
	if [ $r = 0 ]; then
		mkdir -p /mnt/nb/a/b/c && cp /bin/ls /mnt/nb/a/b/c/ && rm -rf /mnt/seed/d1
		j=0; while [ $j -lt 100 ]; do mkdir -p /mnt/w/$j; echo $j > /mnt/w/$j/f; j=$((j+1)); done
		sync; sleep 2; sync
		cp $i $O/$b-crash.img
		dumpfs $O/$b-crash.img 2>/dev/null | grep -iE 'clean|^flags' | head -2 | sed "s/^/S $L $b while mounted /"
		umount /mnt; echo "S $L $b umount exit $?"
		dumpfs /dev/rvnd0$P 2>/dev/null | grep -iE 'clean|^flags' | head -2 | sed "s/^/S $L $b after umount /"
		fsck_ffs -n -f -d /dev/rvnd0$P > $T 2>&1; echo "S $L $b netbsd fsck -fn exit $? $(grep -vE '^\*\*|files,|^$|^clean' $T | head -6 | tr '\n' ';')"
	fi
	vnconfig -u vnd0
done
rm -f $T
cd /root/p/suj && tar czf /root/p/suj-$L.tgz $L
