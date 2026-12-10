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

# newfs -B with the other byte order makes a superblock nobody can read
# (seen on amd64 and hppa, run 48451141554), so the image is made in the
# host's order and converted with fsck_ffs -B, which swaps di_extb too.
HBO=le; [ $(sysctl -n hw.byteorder) = 4321 ] && HBO=be
new() {
	rm -f x.img
	dd if=/dev/zero of=x.img bs=1m count=64 2>/dev/null
	newfs -O 2ea -b 16384 -f 2048 -F x.img > /dev/null || exit 1
	if [ "$1" = ea ]; then
		mnt || exit 1; touch $M/f; setextattr user a $small $M/f; un
	fi
	if [ $BO != $HBO ]; then
		fsck_ffs -B $BO -y x.img 2>&1 | grep -q "CONVERT TO" || { echo "  conversion failed"; exit 1; }
	fi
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
# With "ea", /f (inode 3) already has the attribute; show it before mounting.
start() { echo "--- $1"; new $2; [ "$2" = ea ] && raw 3; n0=$(dmesg | wc -l); mnt || exit 1; }

echo "--- N: what newfs -B makes (-O 2 and -O 2ea, host order $HBO)"
for o in 2 2ea; do for b in le be; do
	rm -f n.img; dd if=/dev/zero of=n.img bs=1m count=64 2>/dev/null
	newfs -O $o -B $b -F n.img > /dev/null 2>&1; echo "  newfs -O $o -B $b rc=$?: $(file n.img | cut -c1-90)"
	echo "    fsck: $(fsck_ffs -f -n n.img 2>&1 | grep -vE '^\*\* |^$|DIOCGDINFO|character device|CONTINUE' | tr '\n' ' ' | cut -c1-200)"
done; done; rm -f n.img

start "F: the fresh image"
un; look

start "P: no extended attribute; write 5000 bytes to a file and remove it"
jot -b y 2500 > $M/g; rm $M/g; un; look

start "A: set a 10-byte attribute"
touch $M/f; i=$(ls -i $M/f | awk '{print $1}')
setextattr user a $small $M/f; un; look $i

start "B: set a 10-byte attribute, then grow it to 5000 bytes"
touch $M/f; i=$(ls -i $M/f | awk '{print $1}')
setextattr user a $small $M/f; un; raw $i; mnt
setextattr user a $big $M/f; un; look $i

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

# The attribute here was put there in the host's order, as on a disk
# brought from a machine of the other byte order, and the kernel then
# works on it through FFS_EI (when the orders differ).
start "G: an attribute made before the conversion; remove the file" ea
rm $M/f; un; look 3

start "H: an attribute made before the conversion; grow it to 5000 bytes" ea
setextattr user a $big $M/f; un; look 3

start "I: an attribute made before the conversion; remove the attribute" ea
rmextattr user a $M/f; un; look 3

# Run 48469422566 left inode 3 unreferenced when the image was read
# (dumpfs, dd) while mounted before rm; this is that order, to see
# whether the reading is what does it.
start "K: as G, but read the image while it is mounted, before rm" ea
raw 3; rm $M/f; un; look 3

start "J: an attribute made before the conversion; read it back" ea
echo "  read back: $(getextattr -q user a $M/f)"; un; look

# Last, since on the control with the orders differing C and this are where the
# guest stopped answering (run 48458034076).
start "R: set a 10-byte attribute, remount, read it back"
touch $M/f; setextattr user a $small $M/f; un
mnt && { echo "  read back: $(getextattr -q user a $M/f)"; un; }
look

echo "=== $L $BO done"
