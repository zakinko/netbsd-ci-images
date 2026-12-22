#!/bin/sh
# Two checks made before sending the ntfs3 v2 patches (2026-12-23).
#   ntfs3-presend-guest.sh <out> <kernel name> <section> [fsstress]
# volmp: readlink of a volume mount point (substitute name
#        \??\Volume{GUID}\) and what it leaves in the kernel log.
# segs:  files whose $DATA takes several MFT records, written by ntfs-3g
#        the way Ernest Borowski's "accept later attribute segments
#        written by ntfs-3g and ntfs" (v3, 2026-12-22) describes, and
#        the crafted first segment at vcn 16 that its 2/3 refuses.
# stress: fsstress, contents before and after a remount.
out=$1 name=$2 sec=$3 fss=$4
here=$(dirname $(readlink -f $0))
d=$here/ntfs3-sashiko
w=/run/w
mkdir -p $out $w && mount -t tmpfs -o size=1g none $w && mkdir -p $w/m
sum=$out/$sec-$name.txt; : > $sum
note() { printf '%s\n' "$*" | tee -a $sum; }
run() { note "\$ $*"; sh -c "$*" > $w/o 2>&1; rc=$?; sed 's/^/  /' $w/o | tee -a $sum; note "  rc $rc"; }
poke() { python3 -I $d/ntfspoke.py "$@" 2>&1 | sed 's/^/  poke: /' | tee -a $sum; }
segs() { python3 -I $here/ntfs3-presend/segs.py "$@" 2>&1 | sed 's/^/  /' | tee -a $sum; }
note "# $sec $name kernel $(uname -r) $(uname -v)"
dmesg -C
nm() { mount -i -t ntfs3 ${2:+-o $2} $p ${1:-$w/m} 2>&1 | sed 's/^/  mount: /' | tee -a $sum; }
um() { umount ${1:-$w/m}; }
kdmesg() { dmesg | grep -E 'ntfs3|KASAN|BUG|WARNING|Call Trace|in fs/ntfs3|of size|located|ni_|ntfs_|indx_|mi_' | head -${1:-30} | sed 's/^/  dmesg: /' | tee -a $sum; dmesg -C; }
# ntfs-3g answers umount before it has written everything; wait for it.
g3() {
	ntfs-3g "$@" $p $w/m 2> $w/e || { note "!! ntfs-3g mount failed: $(cat $w/e)"; return 1; }
	g3pid=$(pidof ntfs-3g | awk '{ print $1 }')
}
g3um() {
	umount $w/m; i=0
	while kill -0 $g3pid 2> /dev/null && [ $i -lt 120 ]; do sleep 0.5; i=$((i + 1)); done
	kill -0 $g3pid 2> /dev/null && note "!! ntfs-3g $g3pid still runs"
}

case $sec in
volmp)
	note "## junctions and volume mount points, with and without a print name"
	# REPARSE_DATA_BUFFER, MS-FSCC 2.1.2.5 (mount point)
	u16() { printf '%s' "$1" | iconv -t UTF-16LE | od -An -tx1 | tr -d ' \n'; }
	le16() { printf '%02x%02x' $(($1 & 255)) $(($1 >> 8)); }
	rp() {	# substitute print
		s=$(u16 "$1"); pr=$(u16 "$2"); sl=$((${#s} / 2)); pl=$((${#pr} / 2))
		body=$(le16 0)$(le16 $sl)$(le16 $sl)$(le16 $pl)$s$pr
		echo 030000a0$(le16 $((${#body} / 2)))0000$body
	}
	G='Volume{01234567-89ab-cdef-0123-456789abcdef}'
	r_v1=$(rp "\\??\\$G\\" '')
	r_v2=$(rp "\\??\\$G\\" "\\\\?\\$G\\")
	r_j1=$(rp '\??\C:\dir' '')
	r_j3=$(rp '\??\C:\dir' 'C:\dir')
	note "  v1 d1: substitute \\??\\$G\\ print (empty)"
	note "  v2 d2: substitute \\??\\$G\\ print \\\\?\\$G\\"
	note "  j1 d3: substitute \\??\\C:\\dir print (empty)"
	note "  j3 d4: substitute \\??\\C:\\dir print C:\\dir"
	rm -f $w/d.raw; truncate -s 64M $w/d.raw
	p=$(losetup -f --show $w/d.raw); mkntfs -F -Q -q -L T $p > /dev/null 2>&1
	nm
	mkdir -p $w/m/dir; echo hi > $w/m/dir/f
	# v*, j*: the record of a symlink, its reparse data replaced.
	for l in v1 v2 j1 j3; do ln -s dir/f $w/m/$l; done
	um
	poke $p reparse v1 $r_v1
	poke $p reparse v2 $r_v2
	poke $p reparse j1 $r_j1
	poke $p reparse j3 $r_j3
	# d*: an empty directory, the reparse point set through ntfs-3g.
	links="v1 v2 j1 j3"
	if g3; then
		mkdir $w/m/d1 $w/m/d2 $w/m/d3 $w/m/d4
		run "setfattr -h -n system.ntfs_reparse_data -v 0x$r_v1 $w/m/d1; setfattr -h -n system.ntfs_reparse_data -v 0x$r_v2 $w/m/d2; setfattr -h -n system.ntfs_reparse_data -v 0x$r_j1 $w/m/d3; setfattr -h -n system.ntfs_reparse_data -v 0x$r_j3 $w/m/d4"
		run "getfattr -h -e hex -n system.ntfs_reparse_data $w/m/d1 | grep -v '^#'; stat -c '%n %F' $w/m/d1 $w/m/d4"
		g3um
		links="$links d1 d2 d3 d4"
	fi
	nm
	for l in $links; do
		dmesg -C
		run "stat -c '%n %F size %s' $w/m/$l; for i in 1 2 3; do readlink $w/m/$l; echo readlink rc \$?; done"
		note "  kernel log lines after lstat and 3 readlink: $(dmesg | grep -c ntfs3)"
		run "ls -d $w/m/$l/"
		kdmesg 8
	done
	for l in v1 j1 j3; do
		sleep 6; dmesg -C
		i=0; while [ $i -lt 40 ]; do readlink $w/m/$l > /dev/null 2>&1; i=$((i + 1)); done
		note "  40 readlink of $l: kernel log lines $(dmesg | grep -c ntfs3), of them 'missing drive separator' $(dmesg | grep -c 'missing drive separator'), 'suppressed' $(dmesg | grep -c suppressed)"
	done
	um; dmesg -C
	losetup -d $p; rm -f $w/d.raw
	;;
segs)
	note "## \$DATA in several MFT records, written by ntfs-3g $(ntfs-3g --version 2>&1 | head -1)"
	rm -f $w/d.raw; truncate -s 64M $w/d.raw
	p=$(losetup -f --show $w/d.raw); mkntfs -F -Q -q -c 512 -L T $p > /dev/null 2>&1
	g3 -o compression || { note END; exit 0; }
	mkdir $w/m/s $w/m/c
	run "setfattr -h -v 0x00000810 -n system.ntfs_attrib_be $w/m/c"
	head -c 8192 /dev/urandom > $w/m/plain
	yes 'a line that compresses well' | head -c 65536 > $w/m/c/small
	# Fragment the free space: 2 KiB files, a file that takes the rest,
	# then every other small file goes.
	python3 -I -c '
import os, sys
d = sys.argv[1]
for i in range(8000):
	with open("%s/%d" % (d, i), "wb") as f:
		f.write(b"\0" * 2048)' $w/m/s
	dd if=/dev/zero of=$w/m/fill bs=64k status=none 2> /dev/null
	python3 -I -c '
import os, sys
for i in range(0, 8000, 2):
	os.unlink("%s/%d" % (sys.argv[1], i))' $w/m/s
	note "  free after fragmenting: $(df -k --output=avail $w/m | tail -1) KiB"
	# 1/3: written densely, then one byte past a hole.
	dd if=/dev/urandom of=$w/m/dense bs=64k count=32 status=none 2>> $w/e; note "  dense write rc $?"
	printf x | dd of=$w/m/dense bs=1 seek=$((200 * 1024 * 1024)) conv=notrunc status=none 2>> $w/e; note "  dense far byte rc $?"
	# 3/3: a compressed file whose runs need more than one record.
	yes 'a line that compresses well' | head -c 3000000 > $w/m/c/comp; note "  comp write rc $?"
	(cd $w/m && sha256sum dense c/comp plain c/small) > $w/h1
	(cd $w/m && stat -c '%n size %s blocks %b' dense c/comp plain c/small) | sed 's/^/  ntfs-3g: /' | tee -a $sum
	g3um
	segs $p segs dense comp plain small
	cp $w/d.raw $w/d0.raw
	note "## read with ntfs3"
	nm
	(cd $w/m && sha256sum dense c/comp plain c/small) > $w/h2 2> $w/e2
	sed 's/^/  /' $w/e2 | tee -a $sum
	for f in dense c/comp plain c/small; do
		a=$(awk -v f=$f '$2 == f { print $1 }' $w/h1); b=$(awk -v f=$f '$2 == f { print $1 }' $w/h2)
		note "  $f: $(stat -c 'size %s' $w/m/$f 2>&1 | sed 's/.*: //'), same contents as ntfs-3g read: $([ -n "$b" ] && [ "$a" = "$b" ] && echo yes || echo NO)"
	done
	kdmesg
	note "## truncate to nothing and write again with ntfs3"
	run "truncate -s 0 $w/m/dense; echo dense rc \$?; truncate -s 0 $w/m/c/comp; echo comp rc \$?; sync; echo again > $w/m/dense; echo write rc \$?; sync"
	um; kdmesg
	segs $p segs dense comp
	run "ntfsfix -n $p"
	nm; run "stat -c '%n size %s' $w/m/dense $w/m/c/comp; cat $w/m/dense"; um; kdmesg
	losetup -d $p
	note "## the only \$DATA segment moved to start at vcn 16"
	cp $w/d0.raw $w/d.raw; p=$(losetup -f --show $w/d.raw)
	segs $p movevcn plain 16
	segs $p movevcn small 16
	nm
	run "wc -c < $w/m/plain"
	run "wc -c < $w/m/c/small"
	um; kdmesg
	losetup -d $p; rm -f $w/d.raw $w/d0.raw
	;;
stress)
	rm -f $w/d.raw; truncate -s 512M $w/d.raw
	p=$(losetup -f --show $w/d.raw); mkntfs -F -Q -q -L T $p > /dev/null 2>&1
	nm
	timeout 900 $fss -d $w/m/fss -n 4000 -p 4 -s 1 > $w/fss.log 2>&1
	note "fsstress exit $?"
	sync
	(cd $w/m && find . -xdev -printf '%i %y %s %p\n') > $w/inodes
	(cd $w/m && find . -type f -print0 | sort -z | xargs -0 -r sha256sum) > $w/h1 2> /dev/null
	um; nm
	(cd $w/m && find . -type f -print0 | sort -z | xargs -0 -r sha256sum) > $w/h2 2> /dev/null
	note "fss: differing after remount $(diff $w/h1 $w/h2 | grep -c '^[<>]') of $(wc -l < $w/h1)"
	um
	awk '$2 == "f" && $3 == 0 { print $1 }' $w/inodes > $w/z
	note "fss: empty \$DATA with runs left: $(python3 -I $here/../mftattr.py $p $(cat $w/z) | grep -c STALE-RUNS) of $(wc -l < $w/z)"
	run "ntfsfix -n $p"
	kdmesg
	losetup -d $p; rm -f $w/d.raw
	;;
esac
note "END"
