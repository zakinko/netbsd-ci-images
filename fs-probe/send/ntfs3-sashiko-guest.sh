#!/bin/sh
# What the sashiko review (2026-12) said about the ntfs3 patches, tried on
# the running kernel.  One section per series.
#   ntfs3-sashiko-guest.sh <out> <kernel name> <section>
out=$1 name=$2 sec=$3
d=$(dirname $(readlink -f $0))/ntfs3-sashiko
w=/run/w
mkdir -p $out $w && mount -t tmpfs -o size=1g none $w && mkdir -p $w/m $w/b
sum=$out/$sec-$name.txt; : > $sum
note() { printf '%s\n' "$*" | tee -a $sum; }
run() { note "\$ $*"; sh -c "$*" > $w/o 2>&1; rc=$?; sed 's/^/  /' $w/o | tee -a $sum; note "  rc $rc"; }
poke() { python3 -I $d/ntfspoke.py "$@" 2>&1 | sed 's/^/  poke: /' | tee -a $sum; }
note "# $sec $name kernel $(uname -r) $(uname -v)"
dmesg -C
img() {	# a fresh 64M volume at $p
	rm -f $w/d.raw; truncate -s 64M $w/d.raw
	p=$(losetup -f --show $w/d.raw); mkntfs -F -Q -q -L T $p > /dev/null 2>&1
}
nm() { mount -t ntfs3 ${2:+-o $2} $p ${1:-$w/m} 2>&1 | sed 's/^/  mount: /' | tee -a $sum; }
um() { umount ${1:-$w/m}; }
kdmesg() { dmesg | grep -E 'ntfs3|KASAN|BUG|WARNING|Call Trace|in fs/ntfs3|of size|located|ni_|ntfs_|indx_' | head -${1:-30} | sed 's/^/  dmesg: /' | tee -a $sum; dmesg -C; }

case $sec in
runoff)
	for k in e0 e1; do
		note "## $k: \$DATA with run_off inside the header"
		img; nm
		head -c 8192 /dev/urandom > $w/m/$k; um
		poke $p dump $k
		poke $p runoff $k $k; poke $p dump $k
		nm
		run "stat -c '%s %b' $w/m/$k"
		if [ $k = e1 ]; then
			# the cluster goes: the path that 03 changes
			run "truncate -s 0 $w/m/$k; echo truncate rc \$?; sync; stat -c '%s %b' $w/m/$k"
		else
			run "head -c 8192 /dev/urandom > $w/m/$k; echo write rc \$?; sync; stat -c '%s %b' $w/m/$k"
		fi
		run "head -c 4096 /dev/urandom > $w/m/$k.x; sync"
		um; kdmesg
		poke $p dump $k
		nm
		run "stat -c '%s %b' $w/m/$k; ls $w/m"
		um; kdmesg
		run "ntfsfix -n $p"
		losetup -d $p
	done
	;;
longname)
	note "## a resident \$FILE_NAME at vcn 1 whose name runs past the record"
	img; nm
	echo x > $w/m/n; ln $w/m/n $w/m/m; um
	poke $p dump n
	poke $p longname n m; poke $p dump n
	nm
	run "stat -c '%s %h' $w/m/n"
	run "touch $w/m/n; sync"
	run "ls $w/m"
	run "mv $w/m/n $w/m/n2; sync"
	run "rm $w/m/n2; sync; ls $w/m"
	um; kdmesg 60
	poke $p dump m
	losetup -d $p
	note "## the same record, unlink of n alone"
	img; nm
	echo x > $w/m/n; ln $w/m/n $w/m/m; um
	poke $p longname n m
	nm
	run "rm $w/m/n; sync; ls $w/m"
	um; kdmesg 60
	losetup -d $p
	;;
link)
	note "## symlinks and junctions whose print name is empty"
	# REPARSE_DATA_BUFFER, MS-FSCC 2.1.2.4 (symlink) and 2.1.2.5 (junction)
	u16() { printf '%s' "$1" | iconv -t UTF-16LE | od -An -tx1 | tr -d ' \n'; }
	le16() { printf '%02x%02x' $(($1 & 255)) $(($1 >> 8)); }
	rp() {	# tag(sym|mnt) substitute print
		s=$(u16 "$2"); pr=$(u16 "$3"); sl=$((${#s} / 2)); pl=$((${#pr} / 2))
		if [ $1 = sym ]; then t=0c0000a0 fl=00000000; else t=030000a0 fl=; fi
		body=$(le16 0)$(le16 $sl)$(le16 $sl)$(le16 $pl)$fl$s$pr
		echo $t$(le16 $((${#body} / 2)))0000$body
	}
	img; nm
	mkdir -p $w/m/dir; echo hi > $w/m/dir/f
	for l in s1 s2 j1 j2 s3; do ln -s dir/f $w/m/$l; done
	um
	poke $p reparse s1 $(rp sym '\??\C:\dir' '')
	poke $p reparse s2 $(rp sym '\??\' '')
	poke $p reparse j1 $(rp mnt '\??\C:\dir' '')
	poke $p reparse j2 $(rp mnt '\??\' '')
	poke $p reparse s3 $(rp sym 'dir\f' 'dir\f')
	nm
	for l in s1 s2 j1 j2 s3; do
		run "stat -c '%n %F size %s' $w/m/$l; readlink $w/m/$l; echo readlink rc \$?; echo len \$(readlink $w/m/$l | wc -c)"
		run "ls -d $w/m/$l/"
	done
	um; kdmesg
	losetup -d $p
	;;
label)
	note "## errno of a long label"
	setlab() { python3 -I -c '
import fcntl, os, sys
fd = os.open(sys.argv[1], os.O_RDONLY)
b = bytearray(256); s = (sys.argv[2] * int(sys.argv[3])).encode(); b[:len(s)] = s
try:
	fcntl.ioctl(fd, 0x41009432, bytes(b)); print("ok")
except OSError as e:
	print(os.strerror(e.errno))' $w/m "$1" $2; }
	for o in "" iocharset=iso8859-1; do
		img; nm $w/m $o
		lp=/proc/fs/ntfs3/$(basename $p)/label
		for n in 128 129 130 200 255; do
			note "  -o ${o:-default} ioctl a x $n: $(setlab a $n)"
		done
		for n in 128 129 130 300 2100; do
			python3 -I -c "import sys; sys.stdout.write('b' * $n)" > $w/l
			cat $w/l > $lp 2> $w/e; note "  -o ${o:-default} /proc b x $n: rc $? $(sed 's/.*: //' $w/e)"
		done
		note "  label now $(wc -c < $lp) bytes"
		um; kdmesg 10
		losetup -d $p
	done
	note "## a label with ':' (ads)"
	img; nm $w/m ads
	lp=/proc/fs/ntfs3/$(basename $p)/label
	printf 'a:b:c' > $lp; note "  written a:b:c, read $(cat $lp)"
	um; nm $w/m ads; note "  after remount $(cat $lp)"
	um; note "  ntfslabel $(ntfslabel $p 2> /dev/null)"
	losetup -d $p
	note "## nocase stream names"
	img
	for o in nocase,ads; do
		nm $w/m $o
		echo f > $w/m/f; echo g > $w/m/g; echo h > $w/m/h
		run "echo 1 > '$w/m/f:é'; echo 2 > '$w/m/f:è'; cat '$w/m/f:é' '$w/m/f:è'"
		# U+0131 and U+017F, whose upper case in \$UpCase is ASCII.
		run "echo 3 > '$w/m/g:SI'; cat '$w/m/g:sı' '$w/m/g:SI'"
		run "echo 4 > '$w/m/h:sı'; cat '$w/m/h:SI' '$w/m/h:sı'"
		run "echo 5 > '$w/m/g:ſ'; cat '$w/m/g:S' '$w/m/g:s' '$w/m/g:ſ'"
		um
	done
	nm $w/m nocase,ads
	run "echo 6 > '$w/m/f:Ä'; cat '$w/m/f:ä'"
	# the dentry of f:Ä was hashed with "ads" set; look it up with it clear
	run "mount -o remount,nocase,ads=0 $w/m; grep ' $w/m ' /proc/mounts; cat '$w/m/f:Ä'; cat '$w/m/f:ä'"
	run "mount -o remount,nocase,ads $w/m; cat '$w/m/f:Ä'; cat '$w/m/f:ä'"
	um; kdmesg
	losetup -d $p
	;;
dirlink)
	img; nm
	note "## what a new symlink is made as (root)"
	mkdir -p $w/m/t/sub $w/m/top/w/priv/hid2 $w/m/top/w/mp/under $w/m/secret/hid
	echo f > $w/m/t/f
	cd $w/m/t
	for x in 'sub ls1' 'sub/ ls2' '../t/sub ls3' '../t/sub/ ls4' 'f lf' 'missing lm' '.. lp' './sub/. ld' 'f:s lfs'; do
		set -- $x; ln -s $1 $2
		note "  $2 -> $1: ntfs_attrib $(getfattr -h -e hex -n system.ntfs_attrib --only-values $2 2> /dev/null | od -An -tx4 | tr -d ' ')"
	done
	cd /
	note "## boundaries (user nobody)"
	chmod 755 $w/m/top; chmod 777 $w/m/top/w; chmod 700 $w/m/top/w/priv $w/m/secret
	mount -t tmpfs none $w/m/top/w/mp
	mount --bind $w/m/top $w/b
	run "stat -c '%a %U %n' $w/m/top/w $w/m/top/w/priv $w/m/secret"
	nb() { setpriv --reuid=65534 --regid=65534 --clear-groups sh -c "cd $1 && ln -s $2 $3 && getfattr -h -e hex -n system.ntfs_attrib --only-values $3 | od -An -tx4" 2>&1 | tr -d ' ' | sed "s|^|  $3 -> $2 ($1): |" | tee -a $sum; }
	nb $w/m/top/w ../../secret/hid o1
	nb $w/m/top/w ../../secret/none o2
	nb $w/b/w ../../secret/hid o3
	nb $w/m/top/w priv/hid2 o4
	nb $w/m/top/w priv/none o5
	nb $w/m/top/w mp/under o6
	nb $w/m/top/w ../w o7
	umount $w/b $w/m/top/w/mp
	note "## rename and link of a symlink to a directory after a remount"
	mkdir -p $w/m/r/sub; ln -s sub $w/m/r/dl; ln -s sub $w/m/r/dk
	um; poke $p dump dl; poke $p index r; nm
	run "getfattr -h -e hex -n system.ntfs_attrib --only-values $w/m/r/dl | od -An -tx4"
	run "mv $w/m/r/dl $w/m/r/dl2; ln $w/m/r/dk $w/m/r/dk2; sync"
	run "setfattr -h -n system.ntfs_attrib -v 0x20040000 $w/m/r/dk; sync; getfattr -h -e hex -n system.ntfs_attrib --only-values $w/m/r/dk | od -An -tx4"
	um; poke $p dump dl2; poke $p dump dk; poke $p index r
	run "ntfsfix -n $p"
	nm; run "ls -l $w/m/r; ls $w/m/r/dl2/ $w/m/r/dk2/"; um
	kdmesg
	losetup -d $p
	;;
esac
note "END"
