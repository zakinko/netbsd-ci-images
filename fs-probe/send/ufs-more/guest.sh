#!/bin/sh
# 一つの細工を一つの起動で起こす。落ちても次の場合に響かないように。
#   guest.sh <image の dir> <ufs1|ufs2> <場合>
# 結果は "R: " で始まる行で標準出力へ。kernel の印字は vng -v の console に出る。
in=$1 n=fbsd-$2-f512 c=$3
here=$(cd "$(dirname "$0")" && pwd)
case $2 in ufs1) t=44bsd ;; *) t=ufs2 ;; esac
w=/run/w
mkdir -p $w && mount -t tmpfs -o size=1g none $w && mkdir -p $w/m
poke() { python3 $here/poke.py "$@"; }
cp --sparse=always $in/$n.img $w/i.img
set -- $(poke get $w/i.img); ncg=$1 ipg=$2 fpg=$3 fsize=$4
i=$w/i.img m=$w/m
say() { echo "R: $c: $*"; }
# mount して $1 を走らせ、umount まで
run() {
	if mount -t ufs -o rw,ufstype=$t $i $m; then
		say "mounted"
		sh -c "$1" 2>&1 | sed "s/^/R: $c:   /"
		umount $m; say "umount $?"
	else
		say "mount refused"
	fi
}
# 普段の仕事: ls、mkdir、書いて消す
work="ls -lR $m > /dev/null; echo ls \$?; mkdir $m/d/x/y; echo mkdir \$?; head -c 9000 /dev/urandom > $m/n; echo write \$?; sync; rm $m/n; echo rm \$?; sync"
sbo() { case $1 in fshift) echo 84 ;; bshift) echo 80 ;; fmask) echo 76 ;; bmask) echo 72 ;;
	frag) echo 56 ;; fragshift) echo 96 ;; inopb) echo 120 ;; cgsize) echo 160 ;; contig) echo 1316 ;; esac; }
cgo() { case $1 in btotoff) echo 84 ;; boff) echo 88 ;; iusedoff) echo 92 ;; freeoff) echo 96 ;;
	clustersumoff) echo 104 ;; clusteroff) echo 108 ;; nclusterblks) echo 112 ;; esac; }
case $c in
F1)	# 2^32 個先の cg を指す 2 fragment の file を消す: cg 0 の 8, 9 が空きになるか
	poke db $i /f 0 $((4294967296 * fpg + 8))
	say "cg0 bits 8-23 before $(poke cgbits $i 0 8 16)"
	run "rm $m/f; echo rm \$?; sync"
	say "cg0 bits 8-23 after  $(poke cgbits $i 0 8 16)" ;;
F2)	# 同じく、block 丸ごと (ufs_free_blocks) を消す: cg 0 の 16-23
	poke db $i /g 0 $((4294967296 * fpg + 16))
	say "cg0 bits 8-23 before $(poke cgbits $i 0 8 16)"
	run "rm $m/g; echo rm \$?; sync"
	say "cg0 bits 8-23 after  $(poke cgbits $i 0 8 16)" ;;
sb:*)	# superblock の一つの値を変える
	set -- $(echo $c | tr ':' ' '); poke sb $i $(sbo $2) $3
	poke dirino $i /d/x $((ipg - 1))
	run "$work; ls -lid $m/d/x; touch $m/d/x; echo touch \$?" ;;
cg:*)	# 全 cg の header の一つの値を変える
	set -- $(echo $c | tr ':' ' '); poke cgall $i $(cgo $2) $3
	run "$work" ;;
0)	poke dirino $i /d/x $((ipg - 1))
	run "$work; ls -lid $m/d/x; touch $m/d/x; echo touch \$?" ;;
esac
say "done"
