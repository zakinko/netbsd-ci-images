#!/bin/sh
# Runs inside the NetBSD guest as root: repro.sh <label> <le|be>
# Makes a UFS2ea file system of the given byte order with newfs -O 2ea,
# and in each case below does one thing to extended attributes on a
# fresh image, then unmounts and looks: the on-disk di_extsize and
# di_extb[0] of the file, the free counts the kernel left in the
# superblock, what fsck_ffs -f -n says, and what the kernel printed.
# When the byte order is not the host's, the kernel goes through FFS_EI.
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
L=$1; BO=$2
D=/root/p/ei/$L-$BO
V=vnd2
M=/mnt/ei
mkdir -p $D $M && cd $D || exit 1
echo "=== $L $BO: $(uname -v); host $(sysctl -n hw.byteorder)"

small=0123456789
big=$(jot -b x 5000 | tr -d '\n')

new() {
	rm -f x.img
	dd if=/dev/zero of=x.img bs=1m count=64 2>/dev/null
	newfs -O 2ea -B $BO -b 16384 -f 2048 -F -s 131072 x.img > /dev/null || exit 1
}
mnt() {
	vndconfig $V x.img || return 1
	mount -t ffs /dev/${V}a $M && return 0
	echo "  mount failed; $(file x.img); disklabel:"; disklabel $V 2>&1 | grep -E '^ +[a-d]:' | sed 's/^/    /'
	dmesg | tail -3 | sed 's/^/  dmesg: /'
	vndconfig -u $V; return 1
}
vndconfig -u $V 2>/dev/null
un() { umount $M; vndconfig -u $V; }
# The value after the first word $1 in dumpfs's superblock part.
field() { dumpfs -s x.img | awk -v k=$1 '{ for (j = 1; j < NF; j++) if ($j == k) { print $(j + 1); exit } }'; }
# On-disk di_extsize (offset 92) and di_extb[0] (offset 96) of inode $1,
# as raw bytes, so the byte order shows.  The inode is in cg 0.
raw() {
	ib=$(field iblkno); fsz=$(field fsize)
	off=$((ib * fsz + $1 * 256))
	echo "  ino $1 extsize $(dd if=x.img bs=1 skip=$((off + 92)) count=4 2>/dev/null | od -An -tx1 | tr -s ' ')" \
	    "extb[0] $(dd if=x.img bs=1 skip=$((off + 96)) count=8 2>/dev/null | od -An -tx1 | tr -s ' ')"
}
look() {	# ino
	[ -n "$1" ] && raw $1
	echo "  superblock: nbfree $(field nbfree) nffree $(field nffree)"
	echo "  fsck_ffs -f -n:"
	fsck_ffs -f -n x.img 2>&1 | grep -vE '^\*\* |^$' | sed 's/^/    /'
	dmesg | sed -n "$((n0 + 1)),\$p" | sed 's/^/  dmesg: /'
}
start() { echo "--- $1"; new; n0=$(dmesg | wc -l); mnt || exit 1; }

start "P: no extended attribute; write 5000 bytes to a file and remove it"
jot -b y 2500 > $M/g; rm $M/g; un; look

start "A: set a 10-byte attribute"
touch $M/f; i=$(ls -i $M/f | awk '{print $1}')
setextattr user a $small $M/f; un; look $i
mnt && { echo "  read back: $(getextattr -q user a $M/f)"; un; }

start "B: set a 10-byte attribute, then grow it to 5000 bytes"
touch $M/f; i=$(ls -i $M/f | awk '{print $1}')
setextattr user a $small $M/f; un; raw $i; mnt
setextattr user a $big $M/f; un; look $i
mnt && { echo "  read back: $(getextattr -q user a $M/f | wc -c) bytes"; un; }

start "C: set a 10-byte attribute, then remove the attribute"
touch $M/f; i=$(ls -i $M/f | awk '{print $1}')
setextattr user a $small $M/f; un; raw $i; mnt
rmextattr user a $M/f; un; look $i

start "D: set a 10-byte attribute, then remove the file"
touch $M/f; i=$(ls -i $M/f | awk '{print $1}')
setextattr user a $small $M/f; un; raw $i; mnt
rm $M/f; un; look $i

start "E: set a 10-byte attribute and remove the file in the same mount"
touch $M/f; i=$(ls -i $M/f | awk '{print $1}')
setextattr user a $small $M/f; rm $M/f; un; look $i

echo "=== $L $BO done"
