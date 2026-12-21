#!/bin/bash
# Run inside the vng guest as root.  Exports tmpfs, ntfs3, ntfs-3g (FUSE)
# and bindfs-over-tmpfs (FUSE) with nfsd, mounts each with NFSv4.2 over
# loopback, and tries user.* xattrs on both sides.
# $1 = label for the kernel under test, $2 = output dir (shared rw dir).
L=$1; OUT=$2
exec > "$OUT/guest-$L.log" 2>&1
set -x
uname -a
ip link set lo up
mkdir -p /run/rpcbind /var/lib/nfs
mount -t tmpfs tmpfs /var/lib/nfs
mkdir -p /var/lib/nfs/v4recovery /var/lib/nfs/rpc_pipefs
touch /var/lib/nfs/etab /var/lib/nfs/rmtab
mount -t tmpfs tmpfs /etc/exports.d 2>/dev/null
: > /tmp/empty; mount --bind /tmp/empty /etc/exports 2>/dev/null
mount -t nfsd nfsd /proc/fs/nfsd
echo 15 > /proc/fs/nfsd/nfsv4leasetime
echo 15 > /proc/fs/nfsd/nfsv4gracetime
rpcbind -w || rpcbind
rpc.mountd -N 2 -N 3
rpc.nfsd -N 3 4
cat /proc/fs/nfsd/versions
sleep 16	# grace period

W=/tmp/w; mkdir -p $W/c $W/under

ops() { grep -E '^proc4ops' /proc/net/rpc/nfsd; }

try() {	# label mountpoint: the filesystem to test is already mounted there
	local n=$1 M=$2
	echo "=== $L $n"
	grep " $M " /proc/mounts || { echo "RESULT $L $n not-mounted"; return; }
	echo local > $M/f
	setfattr -n user.local -v onlocal $M/f; echo "local setfattr rc=$?"
	getfattr -d $M/f
	exportfs -o rw,no_root_squash,fsid=0,no_subtree_check,sync "127.0.0.1:$M"
	exportfs -v
	ops
	mount -t nfs -o vers=4.2,sec=sys 127.0.0.1:/ $W/c; echo "mount rc=$?"
	grep " $W/c " /proc/mounts
	getfattr -n user.local $W/c/f; echo "RESULT $L $n nfs-get rc=$?"
	setfattr -n user.nfs -v fromclient $W/c/f; echo "RESULT $L $n nfs-set rc=$?"
	getfattr -d $W/c/f; echo "RESULT $L $n nfs-list rc=$?"
	echo "-- server side after set"; getfattr -d $M/f
	[ $n = bindfs ] && { echo "-- under bindfs"; getfattr -d $W/under/f; }
	setfattr -x user.nfs $W/c/f; echo "RESULT $L $n nfs-remove rc=$?"
	getfattr -d $M/f
	ops
	umount $W/c
	exportfs -u "127.0.0.1:$M"; exportfs -f
	# nfsd can keep the export busy for a while, so each case gets its
	# own mountpoint and image instead of unmounting and reusing one.
}

mkdir -p $W/tmpfs $W/ntfs3 $W/ntfs-3g $W/bindfs
mount -t tmpfs tmpfs $W/tmpfs; try tmpfs $W/tmpfs

truncate -s 64M $W/a.img; mkntfs -q -F -Q $W/a.img >/dev/null
mount -t ntfs3 -o loop $W/a.img $W/ntfs3; try ntfs3 $W/ntfs3

truncate -s 64M $W/b.img; mkntfs -q -F -Q $W/b.img >/dev/null
ntfs-3g -o permissions,allow_other,streams_interface=xattr $W/b.img $W/ntfs-3g; try ntfs-3g $W/ntfs-3g

mount -t tmpfs tmpfs $W/under
bindfs -o allow_other $W/under $W/bindfs; try bindfs $W/bindfs

echo "=== $L done"
