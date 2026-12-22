#!/bin/sh
# 一つの細工を一つの起動で起こす。落ちても次の場合に響かないように。
#   guest.sh <image の dir> <ufs1|ufs2|ufs2t|big> <場合>
# 結果は "R: " で始まる行で標準出力へ。kernel の印字は vng -v の console に出る。
in=$1 c=$3
here=$(cd "$(dirname "$0")" && pwd)
case $2 in ufs1) t=44bsd ;; *) t=ufs2 ;; esac
img=$2
w=/run/w
mkdir -p $w && mount -t tmpfs -o size=1g none $w && mkdir -p $w/m
poke() { python3 $here/poke.py "$@"; }
case $2 in
big)	i=$in/big.img ;;	# 2 TiB 余りの疎な file、写さずにそのまま使う
ufs2t)	cp --sparse=always $in/fbsd-ufs2-f512t.img $w/i.img; i=$w/i.img ;;
ufs2k)	cp --sparse=always $in/fbsd-ufs2-f1024.img $w/i.img; i=$w/i.img ;;
*)	cp --sparse=always $in/fbsd-$2-f512.img $w/i.img; i=$w/i.img ;;
esac
set -- $(poke get $i); ncg=$1 ipg=$2 fpg=$3 fsize=$4
m=$w/m
say() { echo "R: $c: $*"; }
say "ncg $ncg ipg $ipg fpg $fpg fsize $fsize; sb $(poke sbvals $i)"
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
# cg の奥の block まで使う: 範囲外の添字が cg の buffer の外へ出るように
far="head -c 6000000 /dev/urandom > $m/n; echo write \$?; sync; rm $m/n; echo rm \$?; sync"
sbo() { case $1 in sbsize) echo 104 ;; inopb) echo 120 ;; npsect) echo 132 ;; nsect) echo 168 ;;
	spc) echo 172 ;; ipg) echo 184 ;; fpg) echo 188 ;; fmask) echo 76 ;; nrpos) echo 1360 ;; esac; }
cgo() { case $1 in nclusterblks) echo 112 ;; initediblk) echo 120 ;; esac; }
case $c in
sb:*)	# superblock の一つの値を変える (dirino は fpg/ipg を使うので先に)
	poke dirino $i /d/x $((ipg - 1))
	set -- $(echo $c | tr ':' ' '); poke sb $i $(sbo $2) $3
	run "$work; ls -lid $m/d/x; touch $m/d/x; echo touch \$?" ;;
sb2:*)	# superblock の値をいくつか変える
	poke dirino $i /d/x $((ipg - 1))
	set -- $(echo $c | tr ':' ' '); shift
	while [ $# -ge 2 ]; do poke sb $i $(sbo $1) $2; shift 2; done
	run "$work; ls -lid $m/d/x" ;;
cg:*)	# 全 cg の header の一つの値を変える
	set -- $(echo $c | tr ':' ' '); poke cgall $i $(cgo $2) $3
	run "$work; ls -li $m" ;;
as:*)	# 別の ufstype で mount する。:inopb なら fs_inopb をその型の値にする
	set -- $(echo $c | tr ':' ' '); t=$2
	if [ "$3" = inopb ]; then
		case $t in ufs2) poke sb $i 120 $((fsize * 8 / 256)) ;; *) poke sb $i 120 $((fsize * 8 / 128)) ;; esac
	fi
	run "$work; ls -li $m" ;;
I)	# 最後の cg の最後の inode を新しい file に取らせ、initediblk = ipg で次の cg の inode を初期化させる
	l=$(poke ifill $i)
	poke dirino $i /d/x $((l * ipg + 5))
	nx=$((ncg * fpg + $(poke get $i | cut -d' ' -f6)))
	poke mark $i $nx; say "fragment $nx (inodes of cg $ncg, past the last) before $(poke peek $i $nx)"
	run "ls -li $m/d; head -c 100 /dev/urandom > $m/d/x/n2; echo create \$?; ls -li $m/d/x; sync"
	say "fragment $nx after $(poke peek $i $nx)" ;;
T)	# fs_size の外、最後の cg の末尾の block を g に指させて消す
	set -- $(poke tail $i); say "tail fragment $1 fs_size $2"
	poke db $i /g 0 $1
	run "rm $m/g; echo rm \$?; sync; head -c 30000 /dev/urandom > $m/n; echo write \$?; sync" ;;
H)	# 2^32 fragment より先の cg に /.snap を置き、その下に書いて、mount し直して読む。
	# 32bit で掛けると cg l の場所は wf = l*fpg mod 2^32 へ折り返す。wf からの fpg 個と本来の場所を比べる
	l=$((ncg - 1)) wf=$(((ncg - 1) * fpg % 4294967296))
	say "last cg $l starts at fragment $((l * fpg)), 32-bit product gives $wf (in cg $((wf / fpg))), cg_magic $(poke cgmagic $i $l)"
	say "before: wrapped $(poke hash $i $wf $fpg) true $(poke hash $i $((l * fpg)) $fpg)"
	poke dirino $i /.snap $((l * ipg + 5))
	head -c 30000 /dev/urandom > $w/src
	say "after dirino: wrapped $(poke hash $i $wf $fpg) true $(poke hash $i $((l * fpg)) $fpg)"
	run "ls -lia $m; cp $w/src $m/.snap/n2; echo write \$?; sync; ls -li $m/.snap"
	say "after write: wrapped $(poke hash $i $wf $fpg) true $(poke hash $i $((l * fpg)) $fpg) cg_magic $(poke cgmagic $i $l)"
	if mount -t ufs -o ro,ufstype=$t $i $m; then
		cmp $w/src $m/.snap/n2 && say "read back same"; ls -lia $m $m/.snap 2>&1 | sed "s/^/R: $c:   /"; umount $m
	fi ;;
B0)	# 2 TiB 余りの fs をそのまま
	run "ls -lia $m; mkdir $m/a; echo mkdir \$?; head -c 9000 /dev/urandom > $m/a/n; echo write \$?; sync; rm $m/a/n; echo rm \$?; sync" ;;
far0)	run "$far" ;;
app:*)	# superblock の一つの値を変えて、既に在る file に追記する (新しい inode を取らない)
	set -- $(echo $c | tr ':' ' '); poke sb $i $(sbo $3) $4
	run "head -c 9000 /dev/urandom >> $m/g; echo append \$?; sync" ;;
farsb2:*)	# sb2 と同じ細工で、奥の block まで書く
	set -- $(echo $c | tr ':' ' '); shift
	while [ $# -ge 2 ]; do poke sb $i $(sbo $1) $2; shift 2; done
	run "$far" ;;
farcg:*)	# cg と同じ細工で、奥の block まで書く
	set -- $(echo $c | tr ':' ' '); poke cgall $i $(cgo $2) $3
	run "$far" ;;
0)	poke dirino $i /d/x $((ipg - 1))
	run "$work; ls -lid $m/d/x; touch $m/d/x; echo touch \$?" ;;
esac
say "done"
