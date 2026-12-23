#!/bin/sh
# Runs inside the NetBSD guest as root: ck.sh <label> [T0 T1 ... T14]
# Check-hash tests on FreeBSD UFS2 images, plus quota2 and a benchmark.
# With no test named, runs T1 to T5.
# BO=be in the environment takes the FreeBSD images converted to
# big-endian (plain-be.img.xz and so on, made by mkbe.sh) instead.
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
L=$1
P=/root/p/ck
V=vnd1
M=/mnt/p
cd $P || exit 1
PLAIN=../plain${BO:+-$BO}.img.xz
EAONLY=../eaonly${BO:+-$BO}.img.xz
UFS1=../ufs1${BO:+-$BO}.img.xz
cc -o poke poke.c || exit 1
cc -o fh fh.c || exit 1
mkdir -p $L && cd $L || exit 1
shift
T=" $* "; [ $# -eq 0 ] && T=" T1 T2 T3 T4 T5 "
want() { case $T in *" $1 "*) return 0;; esac; return 1; }
mkdir -p $M
echo "=== $L${BO:+ ($BO)}: $(uname -v)"
q() { grep -vE '^\*\* Phase|^$|DIOCGDINFO|character device|^CONTINUE'; }
mnt() {	# img opts...
	i=$1; shift
	vndconfig $V $i || return 1
	mount -t ffs "$@" /dev/${V}a $M; r=$?
	echo "mount $* $i -> rc=$r"; [ $r = 0 ] || dmesg | tail -2
	return $r
}
un() { umount $M 2>/dev/null; vndconfig -u $V; }
fk() { echo "--- fsck_ffs $*"; fsck_ffs "$@" 2>&1 | q; }

want T0 && {
echo "===== T0 CRC32C: known answers, and the time for one 32 KB cylinder group"
if [ -f src/ffs_ckhash.c ]; then
	cc -O2 -Iinclude -Isrc -o ../bench-$L ../bench.c && ../bench-$L
else
	echo "no source for $L"
fi

}
want T1 && {
echo "===== T1 FreeBSD eaonly: write, then check the hashes"
xz -dc $EAONLY > e1.img
../poke e1.img flags
mnt e1.img && { cp -R /usr/share/misc $M/misc; rm $M/f3; mkdir $M/d; echo y > $M/d/y; ls $M | tr '\n' ' '; echo; }; un
../poke e1.img flags
fk -f -n e1.img
echo "--- dumpfs"; dumpfs -F e1.img 2>&1 | grep -E '^flags' | head -2

}
want T2 && {
echo "===== T2 corruption on FreeBSD plain"
for w in sb cg ino; do
	xz -dc $PLAIN > c-$w.img
	../poke c-$w.img $w 4
	echo "--- $w: mount rw and touch"
	if mnt c-$w.img; then
		cat $M/hello; echo "cat rc=$?"
		dd if=/dev/zero of=$M/new bs=64k count=4 2>&1 | tail -1
		dmesg | tail -3
	fi
	un
	fk -f -n c-$w.img
	fk -f -y c-$w.img
	fk -f -n c-$w.img
	../poke c-$w.img flags
done

}
want T3 && {
echo "===== T3 WAPBL on FreeBSD eaonly"
xz -dc $EAONLY > w.img
mnt w.img -o log && { cp -R /usr/share/misc $M/misc; mkdir $M/d; echo y > $M/d/y; sync; }; un
../poke w.img flags
fk -f -n w.img

}
want T4 && {
echo "===== T4 quota2"
dd if=/dev/zero of=q.img bs=1m count=32 2>/dev/null
newfs -F -s 32m -O2 -q user -q group q.img >/dev/null
mnt q.img && { echo q > $M/q; repquota -u $M | sed -n 1,4p; }; un
../poke q.img flags
fk -f -n q.img

}
want T5 && {
echo "===== T5 benchmark: 3000 files of 8 KB, extract + umount, 7 runs each, alternating"
[ -f ../bench.tar ] || { mkdir -p ../bt && i=0 && while [ $i -lt 3000 ]; do dd if=/dev/urandom of=../bt/f$i bs=8k count=1 2>/dev/null; i=$((i+1)); done && tar -C .. -cf ../bench.tar bt; }
dd if=/dev/zero of=nb.img bs=1m count=64 2>/dev/null
for run in 1 2 3 4 5 6 7; do
	for img in nb fbsd; do
		if [ $img = fbsd ]; then xz -dc $PLAIN > b.img
		else cp nb.img b.img; newfs -F -s 64m -O2 b.img >/dev/null; fi
		mnt b.img >/dev/null || { echo "$img run $run: mount failed"; un; continue; }
		/usr/bin/time -p sh -c "tar -C $M -xf ../bench.tar && umount $M" 2> t.out
		echo "$img run $run: $(awk '/^real/{a=$2}/^user/{b=$2}/^sys/{c=$2}END{print "real "a" user "b" sys "c}' t.out)"
		vndconfig -u $V
	done
done
rm -f b.img nb.img
}
want T6 && {
echo "===== T6 cost of the hashes: the same FreeBSD UFS2 with and without them, 7 runs each, alternating"
[ -f ../bench.tar ] || { mkdir -p ../bt && i=0 && while [ $i -lt 3000 ]; do dd if=/dev/urandom of=../bt/f$i bs=8k count=1 2>/dev/null; i=$((i+1)); done && tar -C .. -cf ../bench.tar bt; }
xz -dc $PLAIN > hash.img
cp hash.img nohash.img && ../poke nohash.img nohash
../poke hash.img flags; ../poke nohash.img flags
tm() {	# label command: time it, print real/user/sys
	/usr/bin/time -p sh -c "$2" 2> t.out
	printf ' %s %s' "$1" "$(awk '/^real/{a=$2}/^sys/{c=$2}END{print a"/"c}' t.out)"
}
for run in 1 2 3 4 5 6 7; do
	for img in hash nohash; do
		cp $img.img b.img
		mnt b.img >/dev/null || { echo "$img run $run: mount failed"; un; continue; }
		printf '%s run %s real/sys:' $img $run
		tm write "tar -C $M -xf ../bench.tar && umount $M"
		mount -t ffs /dev/${V}a $M
		tm stat "ls -lR $M > /dev/null && umount $M"
		mount -t ffs /dev/${V}a $M
		tm remove "rm -rf $M/bt && umount $M"
		echo
		vndconfig -u $V
		[ $run = 1 ] && fk -f -n b.img
	done
done
rm -f b.img hash.img nohash.img
}
want T8 && {
echo "===== T8 no log: a dirty cylinder group is read again for a file handle"
xz -dc $PLAIN > h.img
mnt h.img && {
	for n in 1 2 3; do echo x > $M/a$n; ../fh $M/hello; echo "fh rc=$?"; done
}; un
fk -f -n h.img

}
want T9 && {
echo "===== T9 fsirand, then the inode check-hashes"
xz -dc $PLAIN > r.img
fsirand -F r.img; echo "fsirand rc=$?"
fsck_ffs -f -n r.img > r.out 2>&1; echo "fsck_ffs rc=$?"
echo "BAD INODE CHECK HASH lines: $(grep -c 'BAD INODE CHECK HASH' r.out)"
q < r.out | grep -v 'BAD INODE CHECK HASH' | head -12
mnt r.img -o ro && { cat $M/hello; echo "cat rc=$?"; }; un

}
want T10 && {
echo "===== T10 resize_ffs grows it by 32 MB, then the check-hashes"
xz -dc $PLAIN > g.img
dd if=/dev/zero bs=1m count=32 2>/dev/null >> g.img
ls -l g.img | awk '{print "size", $5}'
resize_ffs -y g.img; echo "resize_ffs rc=$?"
../poke g.img flags
fk -f -n g.img
mnt g.img && { cat $M/hello; echo "cat rc=$?"; echo y > $M/after; echo "write rc=$?"; df -k $M | tail -1; }; un
fk -f -n g.img

}
want T11 && {
echo "===== T11 the other byte order: fsck_ffs -B be, write, check, fsck_ffs -B le"
xz -dc $PLAIN > s.img
fsck_ffs -B be -f -y s.img > s.out 2>&1; echo "fsck_ffs -B be rc=$?"; q < s.out | tail -5
fk -f -n s.img
mnt s.img && {
	cat $M/hello; echo "cat rc=$?"
	cp -R /usr/share/misc $M/misc; rm -f $M/misc/a*; mkdir $M/d; echo y > $M/d/y
	../fh $M/hello; echo "fh rc=$?"
}; un
fk -f -n s.img
fsck_ffs -B le -f -y s.img > s.out 2>&1; echo "fsck_ffs -B le rc=$?"; q < s.out | tail -5
fk -f -n s.img

}
want T12 && {
echo "===== T12 fsck_ffs -b: the first alternate superblock"
xz -dc $PLAIN > a.img
b=$(dumpfs -F a.img 2>/dev/null | awk '{ for (i = 1; i < NF; i++) { if ($i == "sblkno") s = $(i+1); if ($i == "fsize") f = $(i+1) } } END { if (s > 0 && f > 0) print s * f / 512 }')
echo "alternate at sector ${b:-?}"
[ -n "$b" ] && fk -b $b -f -n a.img
rm -f a.img

}
want T13 && {
echo "===== T13 a snapshot kept inside a mounted file system with check-hashes"
mkdir -p /mnt/s
for o in nolog log; do
	xz -dc $PLAIN > n-$o.img
	if [ $o = log ]; then mnt n-$o.img -o log; else mnt n-$o.img; fi && {
		echo x > $M/before
		fssconfig fss0 $M $M/snap; echo "$o: fssconfig rc=$?"
		cp -R /usr/share/misc $M/misc; rm $M/hello; mkdir $M/d; echo y > $M/d/y; sync
		../fh $M/before; echo "$o: fh rc=$?"
		mount -t ffs -o ro /dev/fss0 /mnt/s && {
			ls /mnt/s | tr '\n' ' '; echo
			cat /mnt/s/hello; echo "$o: cat from the snapshot rc=$?"
			umount /mnt/s
		}
		echo "$o: the snapshot says: $(dumpfs /dev/rfss0 2>&1 | grep -E '^flags' | head -1)"
		echo "--- $o: fsck_ffs -f -n of the snapshot"
		fsck_ffs -f -n /dev/rfss0 2>&1 | q | head -8
		fssconfig -u fss0; echo "$o: fssconfig -u rc=$?"
		rm -f $M/snap; sync
	}; un
	fk -f -n n-$o.img
done

}
want T14 && {
echo "===== T14 the root inode with a bad check-hash"
xz -dc $PLAIN > o.img
../poke o.img ino 2
mnt o.img -o ro; un
mnt o.img -o ro,force; un
fk -f -y o.img
mnt o.img && { cat $M/hello; echo "cat rc=$?"; }; un
fk -f -n o.img

}
want T15 && {
echo "===== T15 FreeBSD UFS1: write, with and without -o log, then corruption"
for o in nolog log; do
	xz -dc $UFS1 > u1-$o.img
	../poke u1-$o.img flags
	if [ $o = log ]; then mnt u1-$o.img -o log; else mnt u1-$o.img; fi && {
		cat $M/hello; echo "cat rc=$?"
		cp -R /usr/share/misc $M/misc; rm $M/g; mkdir $M/e; echo y > $M/e/y
		mv $M/d/f $M/d/f2; ../fh $M/hello; echo "fh rc=$?"
		ls $M | tr '\n' ' '; echo
	}; un
	../poke u1-$o.img flags
	fk -f -n u1-$o.img
done
for w in sb cg; do
	xz -dc $UFS1 > u1-$w.img
	../poke u1-$w.img $w
	echo "--- UFS1 $w: mount rw and touch"
	if mnt u1-$w.img; then
		cat $M/hello; echo "cat rc=$?"
		dd if=/dev/zero of=$M/new bs=64k count=4 2>&1 | tail -1
		dmesg | tail -3
	fi
	un
	fk -f -n u1-$w.img
	fk -f -y u1-$w.img
	fk -f -n u1-$w.img
	../poke u1-$w.img flags
done

}
want T16 && {
echo "===== T16 NFS: export a FreeBSD UFS2, write to it over NFS on localhost"
[ -f /etc/exports ] && cp /etc/exports /etc/exports.ck
mkdir -p /mnt/n
for o in nolog log; do
	xz -dc $PLAIN > nfs-$o.img
	if [ $o = log ]; then mnt nfs-$o.img -o log; else mnt nfs-$o.img; fi || { un; continue; }
	echo "$M -maproot=root 127.0.0.1" > /etc/exports
	# Started by hand: rc.d/nfsd refuses unless mountd=YES in rc.conf.
	pgrep -x rpcbind >/dev/null || rpcbind
	if pgrep -x mountd >/dev/null; then kill -HUP $(cat /var/run/mountd.pid); else mountd; fi
	pgrep -x nfsd >/dev/null || nfsd -tun 4
	sleep 2; rpcinfo -p 127.0.0.1 | grep -E 'nfs|mountd' | sort -u -k5 | head -3
	showmount -e 127.0.0.1
	mount_nfs -R 3 127.0.0.1:$M /mnt/n; echo "$o: mount_nfs rc=$?"
	if mount | grep -q ' /mnt/n '; then
		cat /mnt/n/hello; echo "$o: cat rc=$?"
		i=0; while [ $i -lt 300 ]; do echo $i > /mnt/n/f$i || break; i=$((i+1)); done; echo "$o: created $i"
		dd if=/dev/urandom of=/mnt/n/big bs=64k count=64 2>&1 | tail -1
		mkdir /mnt/n/d && i=0 && while [ $i -lt 100 ]; do mv /mnt/n/f$i /mnt/n/d/g$i || break; i=$((i+1)); done; echo "$o: renamed $i"
		i=100; while [ $i -lt 200 ]; do rm /mnt/n/f$i || break; i=$((i+1)); done; echo "$o: removed $((i-100))"
		cp -R /usr/share/misc /mnt/n/misc; echo "$o: cp -R rc=$?"
		echo "$o: entries $(ls /mnt/n | wc -l) in /, $(ls /mnt/n/d | wc -l) in d, sum of d $(cat /mnt/n/d/* | cksum)"
		umount /mnt/n; echo "$o: umount nfs rc=$?"
	fi
	echo > /etc/exports; kill -HUP $(cat /var/run/mountd.pid); sleep 1
	dmesg | grep -i 'check-hash' | tail -3
	un
	fk -f -n nfs-$o.img
	../poke nfs-$o.img flags
done
pkill -x nfsd; pkill -x mountd
[ -f /etc/exports.ck ] && mv /etc/exports.ck /etc/exports

}
want T17 && {
echo "===== T17 FreeBSD eaonly with the check-hash flag cleared: write, then fsck (a kernel without check-hashes can write it too)"
xz -dc $EAONLY > x.img
../poke x.img nohash; ../poke x.img flags
fk -f -n x.img
mnt x.img && { cp -R /usr/share/misc $M/misc; rm $M/f3; mkdir $M/d; echo y > $M/d/y; ls $M | tr '\n' ' '; echo; }; un
../poke x.img flags
fk -f -n x.img
# The control's fsck_ffs does not count the blocks of extended
# attributes (bin/60824); look with the v6 one too.
[ -x $P/v6/fsck_ffs ] && { echo "--- v6 fsck_ffs -f -n"; $P/v6/fsck_ffs -f -n x.img 2>&1 | q; }

}
# R1.. は査読の指摘の再現。対照は直す前の branch (workflow の ctl)。
case $T in *" R"*)
	for d in $P/v5 $P/v6; do [ -d $d/include ] && break; done
	cc -O2 -I$d/include -I$d/src -o $P/sbp $P/sbp.c || echo "sbp did not build";;
esac
bad() { fsck_ffs -f -n $1 > k.out 2>&1; echo "fsck_ffs -f -n $1 rc=$? check-hash lines: $(grep -c 'CHECK HASH' k.out) other: $(q < k.out | grep -vE 'CHECK HASH|files,|^\*\*' | head -6 | tr '\n' ';')"; }
want R1 && {
echo "===== R1 resize_ffs shrinks it, then the inode check-hashes"
xz -dc $PLAIN > z.img
dd if=/dev/zero bs=1m count=64 2>/dev/null >> z.img
resize_ffs -y z.img; echo "grow rc=$?"
mnt z.img && {
	i=0; while [ $i -lt 300 ]; do mkdir $M/d$i && dd if=/dev/urandom of=$M/d$i/f bs=20k count=1 2>/dev/null; i=$((i+1)); done
	echo "made $(ls $M | wc -l) entries"
}; un
dumpfs -F z.img 2>/dev/null | grep -E '^ncg|^cg [0-9]+:' | awk '{print $1, $2, $3}' | tr '\n' ' '; echo
dumpfs -F z.img 2>/dev/null | grep -E '^cg |nifree' | awk '/^cg /{c=$2} /nifree/{for(i=1;i<NF;i++) if($i=="nifree") print "cg", c, "nifree", $(i+1)}' | tr '\n' ' '; echo
bad z.img
resize_ffs -y -s 131072 z.img; echo "shrink rc=$?"
bad z.img
grep 'BAD INODE CHECK HASH' k.out | head -3
mnt z.img && { echo "after shrink: $(ls $M | wc -l) entries, sum $(cat $M/d*/f | cksum)"; }; un

}
want R2 && {
echo "===== R2 fsck_ffs rewrites the first alternate superblock (wrong fs_maxsymlinklen)"
xz -dc $PLAIN > m.img
$P/sbp m.img maxsymlinklen=100
../poke m.img flags
fk -f -y m.img
../poke m.img flags
dumpfs -F m.img 2>&1 | grep -E '^flags' | head -1
bad m.img
b=$(dumpfs -F m.img 2>/dev/null | awk '{ for (i = 1; i < NF; i++) { if ($i == "sblkno" && !s) s = $(i+1); if ($i == "fsize" && !f) f = $(i+1); if ($i == "fpg" && !g) g = $(i+1); if ($i == "ncg" && !n) n = $(i+1) } } END { if (s > 0 && f > 0 && g > 0 && n > 0) print (g * (n - 1) + s) * f / 512 }')
[ -n "$b" ] && {
	{ dd if=/dev/zero bs=64k count=1; dd if=m.img bs=512 skip=$b count=16; } 2>/dev/null > alt.img
	echo "alternate at sector $b: $(../poke alt.img flags)"; rm -f alt.img
	fk -b $b -f -n m.img | head -6
}
mnt m.img && { cat $M/hello; echo "cat rc=$?"; }; un

}
want R3 && {
echo "===== R3 fs_sbsize out of range, as each utility takes it"
for s in 100 1000000 -1; do
	for u in tunefs resize fsck; do
		xz -dc $PLAIN > y.img
		$P/sbp -r y.img sbsize=$s > /dev/null
		case $u in
		tunefs)	tunefs -F -e 2048 y.img > y.out 2>&1; r=$? ;;
		resize)	dd if=/dev/zero bs=1m count=8 2>/dev/null >> y.img; resize_ffs -y y.img > y.out 2>&1; r=$? ;;
		fsck)	fsck_ffs -f -y y.img > y.out 2>&1; r=$? ;;
		esac
		echo "sbsize=$s $u rc=$r: $(q < y.out | grep -vE '^\*\*' | head -3 | tr '\n' ';' | cut -c1-200)"
		ls *.core 2>/dev/null | tr '\n' ' '; rm -f *.core
	done
done
rm -f y.img

}
want R4 && {
echo "===== R4 an old UFS1 superblock with 0x200 in the spare word where fs_flags now is"
dd if=/dev/zero of=old.img bs=1m count=16 2>/dev/null
newfs -F -s 16m -O0 old.img > /dev/null; echo "newfs -O0 rc=$?"
mnt old.img && { echo before > $M/hello; }; un
$P/sbp -r old.img flags=0x200 metackhash=1 noquota=1
dd if=old.img bs=1 skip=$((8192 + 860)) count=512 2>/dev/null | cksum
mnt old.img && { cat $M/hello; echo y > $M/new; echo "write rc=$?"; }; un
dmesg | grep -i 'check-hash' | tail -1
dd if=old.img bs=1 skip=$((8192 + 860)) count=512 2>/dev/null | cksum
fk -f -n old.img
dumpfs -F old.img 2>&1 | grep -E '^flags|check-hash' | head -2
tunefs -F -N old.img 2>&1 | grep -iE 'check-hash|quota'

}
want R5 && {
echo "===== R5 mount -u -o reload over a superblock, then an inode, with a bad check-hash"
for w in sb ino; do
	xz -dc $PLAIN > l-$w.img
	if mnt l-$w.img -o ro; then
		cd $M
		$P/poke $P/$L/l-$w.img $w 2
		sync; sleep 1
		mount -t ffs -u -o ro,reload /dev/${V}a $M; echo "$w: reload rc=$?"
		ls > /dev/null 2>&1; echo "$w: ls rc=$?"
		cd $P/$L
		dmesg | grep -iE 'check-hash' | tail -1
	fi
	un
done

}
want R6 && {
echo "===== R6 a free inode whose stale contents have a bad check-hash is allocated"
xz -dc $PLAIN > i.img
n=
mnt i.img && { echo v > $M/victim; n=$(ls -i $M/victim | awk '{print $1}'); rm $M/victim; echo "victim was inode $n"; }; un
[ -n "$n" ] && $P/sbp -r i.img inomode=$n:0100644
mnt i.img && {
	for k in 1 2 3; do echo $k > $M/n$k; echo "create n$k rc=$? inode $(ls -i $M/n$k 2>/dev/null | awk '{print $1}')"; done
	dmesg | grep -iE 'check-hash|dup alloc' | tail -2
}; un
bad i.img

}
want R7 && {
echo "===== R7 fsck_ffs: a check-hash the operator declines to correct stays wrong"
xz -dc $PLAIN > n.img
mnt n.img && { echo b > $M/b; echo "b is inode $(ls -i $M/b | awk '{print $1}'), hello $(ls -i $M/hello | awk '{print $1}')"; }; un
printf 'rm b\nquit\n' | fsdb -F -f n.img > x.out 2>&1; echo "fsdb rc=$?"
../poke n.img sb; ../poke n.img ino 4
bad n.img
(echo n; echo n; yes y) | fsck_ffs -F -f n.img > n.out 2>&1; echo "fsck_ffs (no, no, then yes) rc=$?"
grep -E 'CHECK HASH|UNREF|RECONNECT|lost\+found|SALVAGE|CORRECT|MARK' n.out | head -12
bad n.img
echo "--- -B with a bad inode and cylinder group, every correction declined"
xz -dc $PLAIN > nb.img
../poke nb.img ino 4; ../poke nb.img cg
(echo y; yes n) | fsck_ffs -F -B be -f nb.img > nb.out 2>&1; echo "fsck_ffs -B be rc=$?"
grep -E 'CHECK HASH|CONVERT|CORRECT' nb.out | head -6
bad nb.img
fsck_ffs -B le -f -y nb.img > nb.out 2>&1; echo "fsck_ffs -B le -y rc=$?"; grep -E 'CHECK HASH' nb.out | head -4
bad nb.img
echo "--- -B with a bad inode, corrected on the way, there and back"
xz -dc $PLAIN > nb.img; ../poke nb.img ino 4
for o in be le; do
	fsck_ffs -B $o -f -y nb.img > nb.out 2>&1; echo "fsck_ffs -B $o -y rc=$?"
	bad nb.img
done
cat > fsy.c <<'EOF'
#include <fcntl.h>
#include <unistd.h>
int main(int c, char **v) { return c < 2 || fsync(open(v[1], O_RDONLY)); }
EOF
cc -o fsy fsy.c
# logcpy from to: only the log, as when nothing else has reached the disk
cat > logcpy.c <<'EOF'
#include <sys/param.h>
#include <ufs/ffs/fs.h>
#include <err.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
int main(int c, char **v)
{
	static union { struct fs fs; char b[SBLOCKSIZE]; } u;
	int f = open(v[1], O_RDONLY), t = open(v[2], O_RDWR);
	uint64_t a, n; char *p;
	if (pread(f, &u, sizeof(u), SBLOCK_UFS2) != sizeof(u)) err(1, "sb");
	a = u.fs.fs_journallocs[0]; n = u.fs.fs_journallocs[1];
	a *= u.fs.fs_journallocs[2]; n *= u.fs.fs_journallocs[2];
	printf("log of %ju bytes at %ju\n", (uintmax_t)n, (uintmax_t)a);
	p = malloc(n);
	if (n == 0 || pread(f, p, n, a) != (ssize_t)n ||
	    pwrite(t, p, n, a) != (ssize_t)n) err(1, "copy");
	return 0;
}
EOF
cc -o logcpy logcpy.c
for w in FreeBSD NetBSD; do
echo "--- -B while our log is in it, a file system $w made"
if [ $w = FreeBSD ]; then xz -dc $PLAIN > nl0.img
else rm -f nl0.img; dd if=/dev/zero of=nl0.img bs=1m count=64 2>/dev/null; newfs -F -s 64m -O2 nl0.img > /dev/null; fi
# the copy is taken before the changes leave the log
mnt nl0.img -o log && { sync; sleep 2; sync; cp nl0.img nl.img; i=0; while [ $i -lt 40 ]; do mkdir $M/l$i; i=$((i+1)); done; ./fsy $M/l39; echo "fsync rc=$?"; cp nl0.img nl2.img; ./logcpy nl2.img nl.img; }; un
cp nl.img nl1.img; echo "without replay: $(fsck_ffs -n -f nl1.img 2>&1 | grep 'files,')"
fsck_ffs -f -y nl1.img > nb.out 2>&1; echo "without -B rc=$?: $(grep -E 'journaled' nb.out) $(grep 'files,' nb.out)"
for o in be le; do
	fsck_ffs -B $o -f -y nl.img > nb.out 2>&1; echo "fsck_ffs -B $o -y rc=$?"
	grep -iE 'JOURNAL|UNREF|CLEAR' nb.out | head -6
	bad nl.img; grep 'files,' k.out
done
mnt nl.img -o ro && echo "dirs $(ls $M | grep -c '^l[0-9]')"; un
done

}
want R8 && {
echo "===== R8 fsck_ffs clears a file that has extended attribute blocks"
xz -dc $EAONLY > xa.img
printf 'rm f2\ninode 5\nlinkcount 0\nquit\n' | fsdb -F -f xa.img > x.out 2>&1
echo "fsdb rc=$?"; grep -E 'ino=|nlink|error' x.out | head -3
fsck_ffs -f -y xa.img > x.out 2>&1; echo "fsck_ffs -f -y rc=$?"; grep -E 'UNREF|CLEAR|EXTATTR|BLK|SUMMARY' x.out | head -6
bad xa.img
echo "--- the same on UFS2ea"
dd if=/dev/zero of=xe.img bs=1m count=32 2>/dev/null
newfs -F -s 32m -O2ea xe.img > /dev/null; echo "newfs -O2ea rc=$?"
n=
mnt xe.img && {
	echo f > $M/f; n=$(ls -i $M/f | awk '{print $1}')
	dd if=/dev/urandom bs=3000 count=1 2>/dev/null | od -An -tx1 | tr -d ' \n' > v.txt
	setextattr user k "$(cat v.txt)" $M/f; echo "setextattr rc=$?"
	lsextattr user $M/f
}; un
[ -n "$n" ] && printf 'rm f\ninode %s\nlinkcount 0\nquit\n' $n | fsdb -F -f xe.img > x.out 2>&1
fsck_ffs -f -y xe.img > x.out 2>&1; echo "fsck_ffs -f -y rc=$?"; grep -E 'UNREF|CLEAR|EXTATTR|BLK|SUMMARY' x.out | head -6
bad xe.img

}
echo "=== $L done"
