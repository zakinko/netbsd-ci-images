#!/bin/sh
# OpenBSD で走る: obsd.sh make|write|check <image>...
M=$1; shift
cc -o sbraw ffs-interop/sbraw.c 2>/dev/null
grep -q '^b4k' /etc/disktab || printf 'b4k|4096 byte sectors:\\\n\t:ty=winchester:se#4096:nt#1:ns#64:nc#512:\n' >> /etc/disktab
sums() { (cd /mnt && for f in s/*; do echo "$f $(cksum < $f)"; done > SUMS); }
chk() { (cd /mnt && [ -f SUMS ] && for f in s/*; do echo "$f $(cksum < $f)"; done | cmp -s - SUMS && echo sums ok || echo SUMS DIFFER); }
put() { mkdir -p /mnt/s; for i in 1 2 3 4 5; do dd if=/dev/random of=/mnt/s/$1$i bs=7777 count=$((i * 9)) 2> /dev/null; done; cp /etc/services /mnt/s/$1sv; echo $1 >> /mnt/s/$1sv; sums; }
at() { case $1 in *4k*) vnconfig -t b4k vnd0 $1 ;; *) vnconfig vnd0 $1 ;; esac > /dev/null || echo "O $b vnconfig failed"; }
m() { mount -t ffs $2 /dev/vnd0c /mnt > o.txt 2>&1; r=$?; echo "O $b mount$2 exit $r $(tail -1 o.txt)"; return $r; }
fs() { fsck_ffs "$@" /dev/rvnd0c > o.txt 2>&1; r=$?; echo "O $b fsck $* exit $r $(grep -vE '^\*\*|files,|^$' o.txt | head -4 | tr '\n' ';')"; }
sb() { sync; echo "O $b sb $(./sbraw $i)"; }
uname -a | cut -c1-60
if [ $M = make ]; then
	for x in "o1 -O1" "o1s -O1" "o2 -O2" "o4k -O2" "o14k -O1"; do
		set -- $x; b=$1; i=img/$1.img; dd if=/dev/zero of=$i bs=1m count=0 seek=128 2> /dev/null
		at $i; newfs $2 /dev/rvnd0c > o.txt 2>&1 || { echo "O $b newfs failed"; tail -3 o.txt; }
		m && { put a; umount /mnt; }; sb
		[ $b = o1s ] || { m && { put b; umount /mnt; }; sb; }
		vnconfig -u vnd0
	done
	exit 0
fi
for i in "$@"; do
	b=$(basename $i .img); n=${b##*-}; at $i; sb
	if [ $M = write ]; then
		case $n in
		n1c)	fs -f -y
			m && { ls -l /mnt/lost+found | sed "s/^/O $b l+f | /"; chflags -R 0 /mnt/lost+found; rm -rf /mnt/lost+found/*
			mkdir -p /mnt/s; j=0; while dd if=/dev/random of=/mnt/s/z$j bs=64k count=16 2> /dev/null; do j=$((j + 1)); done
			rm -f /mnt/s/z$j /mnt/s/z[0-3]; sums; echo "O $b files $(ls /mnt/s | wc -l)"; umount /mnt; } ;;
		*)	m && { chk; put ob; df -k /mnt | tail -1; umount /mnt; }; sb
			m && { put oc; umount /mnt; } ;;
		esac
		sb
	else
		fs -n -f
		m && { echo "O $b $(chk) $(df -k /mnt | tail -1)"; du -sk /mnt | sed "s/^/O $b du /"; put od; umount /mnt; }
		fs -n -f; sb
	fi
	vnconfig -u vnd0
done
