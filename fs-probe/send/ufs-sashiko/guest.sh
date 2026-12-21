#!/bin/sh
# sashiko の指摘を起こす。
#   guest.sh <image の dir> <out> <label>
in=$1 out=$2 label=$3
here=$(cd "$(dirname "$0")" && pwd)
w=/run/w
mkdir -p "$out" $w && mount -t tmpfs -o size=4g none $w && mkdir -p $w/m
sum=$out/$label.txt; : > $sum
note() { printf '%s\n' "$*" | tee -a $sum; }
note "# $label kernel $(uname -r) $(uname -v) cmdline: $(cat /proc/cmdline | grep -o 'kasan[^ ]*')"
spoke() { python3 $here/../ufs-suj-poke.py "$@"; }
cpoke() { python3 $here/poke.py "$@"; }
kasan() { dmesg | grep -c 'BUG: KASAN'; }
dbg() { dmesg | grep -o 'ufs-dbg: [a-z ]*\(clean\|read-only\)' | sort | uniq -c | tr '\n' ';'; }
sbsum() { dd if=$1 bs=8192 skip=8 count=1 iflag=direct 2>/dev/null | sha256sum | cut -c1-12; }
new() { cp --sparse=always $in/$1.img $w/i.img; case $1 in *ufs2*) spoke nohash $w/i.img ;; esac; }
for n in freebsd-ufs2-suj freebsd-ufs1-suj; do
	case $n in *ufs1*) t=44bsd ;; *) t=ufs2 ;; esac
	set -- $(cpoke get $in/$n.img); ncg=$1 fsize=$2 cs=$3
	note "## $n ncg $ncg fsize $fsize cssize $cs"
	# R: remount ro の後に work が superblock を書くか
	echo 100 > /proc/sys/vm/dirty_writeback_centisecs
	new $n; l=$(losetup -f --show $w/i.img); dmesg -C
	mount -t ufs -o rw,ufstype=$t $l $w/m && head -c 4000000 /dev/urandom > $w/m/f && sync && sleep 2
	rm $w/m/f; mount -o remount,ro $w/m; a=$(sbsum $l); sleep 6; sync; b=$(sbsum $l)
	note "R remount ro: superblock on disk $a -> $b $( [ $a = $b ] && echo unchanged || echo CHANGED) clean $(spoke get $w/i.img); $(dbg)"
	umount $w/m; losetup -d $l
	# U: umount の間に work が走るか
	new $n; dmesg -C
	mount -t ufs -o rw,ufstype=$t $w/i.img $w/m && head -c 4000000 /dev/urandom > $w/m/f && sync && sleep 2
	rm $w/m/f; umount $w/m
	note "U umount: clean $(spoke get $w/i.img); $(dbg)"
	# C: fs_cssize
	for v in asis $((ncg * 16)) $((ncg * 16 - 16)) 0 4294967295; do
		new $n; [ $v = asis ] || cpoke cssize $w/i.img $v
		dmesg -C
		if mount -t ufs -o rw,ufstype=$t $w/i.img $w/m 2>/dev/null; then
			r="mounted $(awk -v m=$w/m '$2 == m { print substr($4, 1, 2) }' /proc/mounts)"
			mkdir -p $w/m/c && head -c 3000000 /dev/urandom > $w/m/c/f && sync && rm -rf $w/m/c && sync
			umount $w/m; r="$r umount $?"
		else
			r="mount refused"
		fi
		note "C cssize $v: $r, KASAN reports $(kasan): $(dmesg | grep -m2 -E 'BUG: KASAN|fs_cssize|failed during|Write of size|Read of size' | cut -c1-140 | tr '\n' ';')"
		dmesg | grep -A12 -m1 'BUG: KASAN' | sed 's/^/C|   /' >> $sum
		losetup -D
	done
	echo 500 > /proc/sys/vm/dirty_writeback_centisecs
	dmesg | grep -E 'WARNING|BUG|Oops' | head -3 | tee -a $sum
	losetup -D
done
