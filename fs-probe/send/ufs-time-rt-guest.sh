#!/bin/sh
# UFS1 の 32bit の日付を読み書きする (ufs-time.yml)。
#   ufs-time-rt-guest.sh <image の dir> <out> <label>
# FreeBSD 15.0 が作った fb-ufs1 と fb-ufs2 (対照)、NetBSD の netbsd-ffs1
# を、まず ro で読み、次に rw で日付を付け、mount し直して読む。fb-ufs1 に
# 書いたものは <out>/linux-<label>.img.gz に置き、FreeBSD で読む。
in=$1 out=$2 label=$3
w=/run/w
mkdir -p "$out" $w && mount -t tmpfs -o size=6g none $w && mkdir $w/m
sum=$out/$label.txt; : > $sum
note() { printf '%s\n' "$*" | tee -a $sum; }
note "# $label kernel $(uname -r) $(uname -v)"
for n in fb-ufs1 fb-ufs2 netbsd-ffs1; do
	case $n in *ufs2) t=ufs2 ;; *) t=44bsd ;; esac
	cp --sparse=always $in/$n.img $w/i.img
	note "## $n"
	l=$(losetup -f --show $w/i.img)
	mount -t ufs -o ro,ufstype=$t $l $w/m || { note "!! mount"; losetup -d $l; continue; }
	for f in $w/m/t* $w/m/src/t2040; do
		[ -f $f ] && note "$label read ${f#$w/m/} $(stat -c %Y $f) $(date -u -d @$(stat -c %Y $f) +%FT%T)"
	done
	umount $w/m
	mount -t ufs -o rw,ufstype=$t $l $w/m || { note "!! mount rw"; losetup -d $l; continue; }
	for d in 1960-01-01 1969-12-31T23:59:59 1970-01-02 2038-01-19T03:14:08 2040-01-01 2100-01-01 2106-02-07T06:28:15 2110-01-01; do
		touch -d "${d}Z" $w/m/w$d
	done
	for p in cached cold; do
		for f in $w/m/w*; do note "$label $p ${f#$w/m/} $(stat -c %Y $f) $(date -u -d @$(stat -c %Y $f) +%FT%T)"; done
		umount $w/m; echo 3 > /proc/sys/vm/drop_caches
		mount -t ufs -o ro,ufstype=$t $l $w/m
	done
	umount $w/m; losetup -d $l
	case $n in fb-ufs1) gzip -1 -c $w/i.img > $out/linux-$label.img.gz ;; esac
done
dmesg | grep -E 'KASAN|WARNING: CPU|BUG:|Call Trace|ufs' | head -20 | tee -a $sum
