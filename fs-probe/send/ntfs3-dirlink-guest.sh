#!/bin/sh
# ntfs3: directory への symlink を directory として作るか。
#   ntfs3-dirlink-guest.sh <out> <label>
# <out>/<label>.txt に結果、<out>/<label>-links.raw に Windows で見る volume。
out=$1 label=$2
w=/run/w
mkdir -p $out $w && mount -t tmpfs -o size=1g none $w && mkdir $w/m
sum=$out/$label.txt; : > $sum
note() { printf '%s\n' "$*" | tee -a $sum; }
note "# $label kernel $(uname -r) $(uname -v)"
dmesg -C
m=$w/m
nm() { mount -t ntfs3 $1 $m 2> $w/mnt.err || { note "!! mount failed: $(cat $w/mnt.err)"; exit 1; }; }

truncate -s 64M $w/v.raw; echo 'type=7' | sfdisk -q $w/v.raw
l=$(losetup -f -P --show $w/v.raw); mkntfs -Q -q -L T ${l}p1 > /dev/null 2>&1
nm ${l}p1

mkdir -p $m/top/sub/deep $m/links/in
echo hello-f > $m/top/f; echo hello-inner > $m/top/sub/inner
echo hello-deep > $m/top/sub/deep/x
cd $m/links
ln -s ../top/sub d-up
ln -s ../top/sub/ d-slash
ln -s ./../top/./sub/deep d-dots
ln -s .. d-parent
ln -s in d-same
ln -s ../top/f f-up
ln -s ../top/sub/inner f-inner
ln -s ../top/missing x-missing
ln -s d-up c-through
ln -s /abs/top/sub a-abs
ln -s ../../top/sub in/d-up2
# 作った後で、先の種類を入れ替える (作った時の種類のまま残るはず)
mkdir $m/top/later; ln -s ../top/later l-was-dir; rmdir $m/top/later; echo now-file > $m/top/later
cd /

attr() { getfattr -h -n system.ntfs_attrib -e hex --only-values "$1" 2> /dev/null | od -An -tx1 | tr -d ' \n'; }
look() {	# 段
	for p in $m/links/* $m/links/in/d-up2; do
		[ -L "$p" ] || continue
		n=${p#$m/links/}
		if [ -d "$p" ]; then r="dir, $(ls -A "$p/" 2> /dev/null | wc -l) entries"
		elif [ -f "$p" ]; then r="file '$(head -1 "$p")'"
		else r="does not resolve"; fi
		note "$1 $n -> $(readlink "$p"): $r; ntfs_attrib $(attr "$p")"
	done
}
look created
umount $m; nm ${l}p1
look remount

# mount し直した後に inode を更新する (std_fa が disk と親の名前へ書き戻される)
for p in $m/links/* $m/links/in/d-up2; do [ -L "$p" ] && touch -h "$p" && chown -h 1:1 "$p"; done
umount $m; nm ${l}p1
look touched
ls -l --full-time $m/links > /dev/null
python3 -c 'import os,sys
for e in sorted(os.scandir(sys.argv[1]), key=lambda e: e.name):
    print("dtype", e.name, "symlink" if e.is_symlink() else "dir" if e.is_dir(follow_symlinks=False) else "file")' $m/links | sed 's/^/touched /' | tee -a $sum

# 消す: unlink は通り、rmdir は ENOTDIR、remount 後に残らない
rmdir $m/links/d-same 2> $w/e; note "rmdir d-same: rc $? $(sed 's/.*: //' $w/e)"
rm $m/links/d-same; note "rm d-same: rc $?"
mkdir $m/links/d-same && rmdir $m/links/d-same; note "mkdir+rmdir same name: rc $?"
umount $m; nm ${l}p1
[ -e $m/links/d-same ] || [ -L $m/links/d-same ]; note "d-same after remount: $([ $? = 0 ] && echo present || echo gone)"
umount $m
ntfsfix -n ${l}p1 > $w/fix 2>&1; note "ntfsfix -n: rc $?"
losetup -d $l
cp $w/v.raw $out/$label-links.raw

dmesg > $w/dmesg
note "kernel: $(grep -cE 'KASAN|WARNING|BUG|ntfs3.*(error|corrupt)' $w/dmesg) KASAN/WARNING/BUG/ntfs3 error lines"
grep -E 'KASAN|WARNING|BUG|ntfs3' $w/dmesg | head -20 | sed 's/^/  /' | tee -a $sum
note END
