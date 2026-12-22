#!/bin/sh
# 2 TiB 余りの UFS2 を disk として受け取って、2^32 fragment より先の cg を読み書きする。
#   big.sh <host が数えた値の file> <9p 越しの同じ image> <結果の file>
# 結果は "R: " で始まる行を標準出力と結果の file へ (console は先頭を落とすことがある)。
here=$(cd "$(dirname "$0")" && pwd)
. "$1"			# hsize hsb hcgl l ncg ipg fpg fsum
nine=$2 res=$3
say() { echo "R: $*"; echo "R: $*" >> $res; }
poke() { python3 $here/poke.py "$@"; }
w=/run/w; mkdir -p $w && mount -t tmpfs -o size=1g none $w && mkdir -p $w/m; m=$w/m
d=$(readlink -f /dev/disk/by-id/*virtme_disk_big 2>/dev/null | head -1)
if [ ! -b "$d" ]; then
	for b in /sys/block/*; do
		[ $(($(cat $b/size) * 512)) = "$hsize" ] && d=/dev/${b##*/}
	done
fi
say "disk $d"; ls /sys/block | tr '\n' ' ' | sed 's/^/R:   /'; echo
[ -b "$d" ] || { say "no disk"; exit 0; }
gs=$(blockdev --getsize64 $d)
gsb=$(poke get $d | cut -d' ' -f1-3); gcg=$(poke cgmagic $d $l)
say "host: size $hsize sb(ncg ipg fpg) $hsb cg$l $hcgl"
say "disk: size $gs sb(ncg ipg fpg) $gsb cg$l $gcg"
ns=$(stat -c %s $nine); nsb=$(poke get $nine 2>&1 | tail -1 | cut -c1-60); ncgm=$(poke cgmagic $nine $l 2>&1 | tail -1 | cut -c1-60)
say "9p:   size $ns sb(ncg ipg fpg) $nsb cg$l $ncgm"
if [ "$gs" != "$hsize" ] || [ "$gsb" != "$hsb" ] || [ "$gcg" != "$hcgl" ]; then
	say "disk differs from host, stop"; exit 0
fi
i=$d
wf=$((l * fpg % 4294967296))
say "cg $l starts at fragment $((l * fpg)); 32-bit product gives $wf (cg $((wf / fpg))); 2^32 mod fpg = $((4294967296 % fpg))"
# 1. ro: /f の inode を cg l へ移して読む
mount -t ufs -o ro,ufstype=ufs2 $i $m && { say "ro before move: $(sha256sum $m/f | cut -c1-16) (host $fsum)"; umount $m; } || say "ro mount refused before move"
n=$((l * ipg + 5)); poke dirino $i /f $n; say "/f now inode $n"
poke dirino $i /.snap $((l * ipg + 6)); say "/.snap now inode $((l * ipg + 6))"
h0="wrapped $(poke hash $i $wf $fpg) true $(poke hash $i $((l * fpg)) $fpg)"; say "before mounts: $h0"
if mount -t ufs -o ro,ufstype=ufs2 $i $m; then
	say "ro mounted"; ls -li $m 2>&1 | sed 's/^/R:   /'
	s=$(sha256sum $m/f 2>&1 | cut -c1-16); say "ro /f: $s (host $fsum) $( [ "$s" = "$fsum" ] && echo same || echo DIFFERENT)"
	umount $m
else say "ro mount refused"; fi
# 2. rw: /.snap (cg l) の下に書いて、mount し直して読む
head -c 30000 /dev/urandom > $w/src
if mount -t ufs -o rw,ufstype=ufs2 $i $m; then
	say "rw mounted"
	cp $w/src $m/.snap/n2; say "write $?"; sync; ls -li $m/.snap 2>&1 | sed 's/^/R:   /'
	umount $m; say "umount $?"
	if mount -t ufs -o ro,ufstype=ufs2 $i $m; then
		cmp $w/src $m/.snap/n2 && say "rw read back same" || say "rw read back DIFFERENT"
		s=$(sha256sum $m/f 2>&1 | cut -c1-16); say "after rw, /f: $s $( [ "$s" = "$fsum" ] && echo same || echo DIFFERENT)"
		umount $m
	fi
else say "rw mount refused"; fi
say "after: wrapped $(poke hash $i $wf $fpg) true $(poke hash $i $((l * fpg)) $fpg) cg$l $(poke cgmagic $i $l)"
say "done"
