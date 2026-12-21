#!/bin/sh
# fs_cssize の上限、端の inode 番号、範囲外の fragment を起こす。
#   guest.sh <image の dir> <out> <label>
in=$1 out=$2 label=$3
here=$(cd "$(dirname "$0")" && pwd)
w=/run/w
mkdir -p "$out" $w && mount -t tmpfs -o size=2g none $w && mkdir -p $w/m
sum=$out/$label.txt; : > $sum
note() { printf '%s\n' "$*" | tee -a $sum; }
poke() { python3 $here/poke.py "$@"; }
note "# $label kernel $(uname -r) $(uname -v)"
for n in fbsd-ufs2-f512 fbsd-ufs1-f512; do
	case $n in *ufs1*) t=44bsd ;; *) t=ufs2 ;; esac
	set -- $(poke get $in/$n.img); ncg=$1 ipg=$2 fpg=$3 fsize=$4 cs=$5
	note "## $n ncg $ncg ipg $ipg fpg $fpg fsize $fsize cssize $cs (summaries end at the buffer: $([ $((ncg * 16 % fsize)) = 0 ] && echo yes || echo NO))"
	run() {	# <名前> <mount の後にすること>
		dmesg -C
		if mount -t ufs -o rw,ufstype=$t $w/i.img $w/m 2>/dev/null; then
			sh -c "$2" > $w/r 2>&1; r="mounted, $(tr '\n' ' ' < $w/r | cut -c1-100)"
			umount $w/m; r="$r umount $?"
		else
			r="mount refused"
		fi
		note "$1: $r; KASAN $(dmesg | grep -c 'BUG: KASAN') WARNING $(dmesg | grep -c 'WARNING:')"
		dmesg | grep -m4 -E 'BUG: KASAN|WARNING:|fs_cssize|ufs|UFS|Read of size|Write of size| ufs_[a-z_]+\+' | cut -c1-160 | sed 's/^/    | /' | tee -a $sum
		losetup -D
	}
	new() { cp --sparse=always $in/$n.img $w/i.img; }
	# C: fs_cssize が要約に要る fragment より大きい
	for v in asis $((ncg * 16)) $(((ncg * 16 + fsize - 1) / fsize * fsize + fsize)) 4294967295; do
		new; [ $v = asis ] || poke set $w/i.img cssize $v
		run "C cssize $v" "mkdir $w/m/c && head -c 300000 /dev/urandom > $w/m/c/f && sync && rm -rf $w/m/c"
	done
	# N: fs_ncg と fs_cssize がつじつまの合う巨大な値
	new; poke set $w/i.img ncg 268435455; poke set $w/i.img cssize 4294967280
	run "N ncg 268435455 cssize 4294967280" "true"
	# I: 項目の inode 番号が fs_ncg * fs_ipg、その下に mkdir
	new; poke dirino $w/i.img /d/x $((ncg * ipg))
	run "I d/x ino $((ncg * ipg))" "ls -id $w/m/d/x; mkdir $w/m/d/x/y; echo mkdir \$?"
	# A: 最後の fragment が fs_ncg 番目の cg を指す file を伸ばす
	new; poke db0 $w/i.img /f $((ncg * fpg))
	run "A f db0 $((ncg * fpg))" "head -c 1000 /dev/zero >> $w/m/f; echo append \$?; sync"
	if [ $t = ufs2 ]; then
		# G: fs_size を cg より 2 つ大きくし、伸ばす fragment は cg ncg+1 に (goal の経路)
		new; poke size $w/i.img $(((ncg + 2) * fpg)); poke db0 $w/i.img /f $(((ncg + 1) * fpg))
		run "G fs_size +2 cg, f db0 $(((ncg + 1) * fpg))" "head -c 1000 /dev/zero >> $w/m/f; echo append \$?; sync"
		# W: 2^32 個先の cg を指す (unsigned の cgno では 0 に戻る)
		new; poke db0 $w/i.img /f $((4294967296 * fpg + 8))
		run "W f db0 2^32*fpg+8" "head -c 1000 /dev/zero >> $w/m/f; echo append \$?; sync"
	fi
	# 対照: 細工なしで同じ操作
	new; run "0 untouched" "mkdir $w/m/d/x/y && head -c 1000 /dev/zero >> $w/m/f && sync && echo ok"
done
