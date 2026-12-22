#!/bin/sh
# Run several sections in one boot.
#   run.sh <out> <kernel name> <fsstress> <section>...
out=$1 name=$2 fss=$3; shift 3
g=$(dirname $(dirname $(readlink -f $0)))
for s in "$@"; do
	case $s in
	volmp|segs|stress) sh $g/ntfs3-presend-guest.sh $out $name $s $fss ;;
	*) sh $g/ntfs3-sashiko-guest.sh $out $name $s ;;
	esac
done
