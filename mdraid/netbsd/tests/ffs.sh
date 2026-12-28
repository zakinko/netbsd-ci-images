#!/bin/sh
# A file system with a journal on a RAID1 and a RAID5: written, checked, and
# read without each of the members.  Runs as root under NetBSD.
#
# usage: ffs.sh vector-directory work-directory

PATH=/sbin:/usr/sbin:/bin:/usr/bin
vec=$1 work=$2 files=/etc/rc.d bad=0

check()
{
	if diff -r $files "$1"; then
		echo "ok $2"
	else
		echo "bad $2"
		bad=1
	fi
}

mkdir -p "$work/mnt"
for a in r1-1.2 r5-ls; do
	n=0
	set --
	for f in "$vec/images/$a"/m*.xz; do
		xz -dc "$f" >"$work/$n.img"
		vndconfig vnd$n "$work/$n.img" || exit 1
		set -- "$@" /dev/vnd${n}d
		n=$((n + 1))
	done
	mdassemble -w -c t "$@" >/dev/null || exit 1
	newfs -O2 -F -s "$(dmsetup table t | awk '{print $2}')" \
	    /dev/mapper/rt >/dev/null
	mount -t ffs -o log /dev/mapper/t "$work/mnt" || exit 1
	for k in 1 2 3 4; do
		cp -R $files "$work/mnt/$k"
		check "$work/mnt/$k" "$a $k"
		[ $k -eq 4 ] || rm -r "$work/mnt/$k"
	done
	umount "$work/mnt"
	fsck_ffs -fn /dev/mapper/rt >/dev/null || { echo "bad $a fsck"; bad=1; }
	dmsetup remove t
	for out; do
		rest=
		for d; do
			[ "$d" = "$out" ] || rest="$rest $d"
		done
		mdassemble -c t $rest >/dev/null
		mount -t ffs -o ro /dev/mapper/t "$work/mnt"
		check "$work/mnt/4" "$a without $out"
		umount "$work/mnt"
		dmsetup remove t
	done
	while [ $n -gt 0 ]; do
		n=$((n - 1))
		vndconfig -u vnd$n
	done
done
exit $bad
