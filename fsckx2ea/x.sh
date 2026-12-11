#!/bin/sh
# Runs inside the guest as root: x.sh <label> <bindir> [newfs options]
# <bindir> holds the newfs and fsck_ffs to use.  A UFS2ea image on vnd0,
# fresh from newfs and then after fsck_ffs -y -f; each time the magics
# on the vnd and on an internal snapshot (fss0) are printed, and
# fsck_ffs -n -X is run on the mounted file system.
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
cd /root/p/w0 || exit 1
L=$1 B=$2
shift 2
# -O 2ea unless the options name a format: newfs keeps eaflag once set.
case " $* " in *" -O "*) ;; *) set -- -O 2ea "$@" ;; esac
R=$(sysctl -n kern.rawpartition | tr 0123 abcd)
echo "=== $L: $(uname -v | cut -c1-60) newfs=$B/newfs $*"
mkdir -p /mnt/x
dd if=/dev/zero of=x.img bs=1m count=64 2>/dev/null
vndconfig vnd0 x.img || exit 1
$B/newfs "$@" /dev/rvnd0a > /dev/null || exit 1
round() {
	echo "--- $1"
	echo "disk:     $(./sbm /dev/rvnd0$R)"
	o=$($B/fsck_ffs -n -f /dev/rvnd0a 2>&1 | grep -vE '^\*\*|files,|^$' | tr '\n' '|')
	echo "fsck -n -f (unmounted): ${o:-clean}"
	mount /dev/vnd0a /mnt/x || { echo "mount failed"; return; }
	fssconfig -c fss0 /mnt/x /mnt/x/snapf || { umount /mnt/x; return; }
	echo "snapshot: $(./sbm /dev/rfss0)"
	fssconfig -u fss0; rm -f /mnt/x/snapf
	for t in /mnt/x /dev/rvnd0a; do
		$B/fsck_ffs -n -X $t > out 2>&1; rc=$?
		o=$(grep -vE '^\*\*|files,|^$' out | tr '\n' '|')
		echo "fsck -n -X $t (mounted): rc=$rc ${o:-clean}"
	done
	umount /mnt/x
}
round "fresh from newfs"
o=$($B/fsck_ffs -y -f /dev/rvnd0a 2>&1 | grep -vE '^\*\*|files,|^$' | tr '\n' '|')
echo "fsck -y -f: $o"
round "after fsck -y -f"
vndconfig -u vnd0; rm -f x.img
