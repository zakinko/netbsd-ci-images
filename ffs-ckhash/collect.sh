#!/bin/sh
# Runs inside the guest as root: collect.sh <dir>...
# Writes to stdout a gzip'd tar of the images in the label directories
# named, for FreeBSD to check.  An image in big-endian order, which
# FreeBSD cannot read, goes in as <name>-le.img, converted back with
# fsck_ffs -B le.
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
cd /root/p/ck || exit 1
mkdir -p out && rm -f out/*
for d in "$@"; do
	for i in $d/*.img; do
		[ -f "$i" ] || continue
		n=$(echo $d | tr / -)-$(basename $i .img)
		case $(./poke $i flags) in
		*" swapped "*)	[ "$(sysctl -n hw.byteorder)" = 4321 ] && cp $i out/$n.img && continue ;;
		*)		[ "$(sysctl -n hw.byteorder)" = 1234 ] && cp $i out/$n.img && continue ;;
		esac
		cp $i out/$n-le.img && fsck_ffs -B le -f -y out/$n-le.img > /dev/null 2>&1
		echo "$n: converted to little-endian, rc=$?" >&2
	done
done
cd out && tar czf - *.img
