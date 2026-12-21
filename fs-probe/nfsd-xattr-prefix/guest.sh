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

W=/tmp/w; mkdir -p $W/m $W/c $W/under
IMG=$W/ntfs.img
fid=100

ops() { grep -E '^proc4ops' /proc/net/rpc/nfsd; }

try() {	# label: $W/m is already mounted with the filesystem to test
	local n=$1
	fid=$((fid+1))
	echo "=== $L $n"
	grep " $W/m " /proc/mounts
	echo local > $W/m/f
	setfattr -n user.local -v onlocal $W/m/f; echo "local setfattr rc=$?"
	getfattr -d $W/m/f; [ $n = bindfs ] && getfattr -d $W/under/f
	exportfs -o rw,no_root_squash,fsid=0,no_subtree_check,sync "127.0.0.1:$W/m"
	exportfs -v
	ops
	mount -t nfs -o vers=4.2,sec=sys 127.0.0.1:/ $W/c; echo "mount rc=$?"
	getfattr -n user.local $W/c/f; echo "RESULT $L $n nfs-get rc=$?"
	setfattr -n user.nfs -v fromclient $W/c/f; echo "RESULT $L $n nfs-set rc=$?"
	getfattr -d $W/c/f; echo "RESULT $L $n nfs-list rc=$?"
	setfattr -x user.nfs $W/c/f; echo "RESULT $L $n nfs-remove rc=$?"
	getfattr -d $W/m/f; [ $n = bindfs ] && getfattr -d $W/under/f
	ops
	umount $W/c
	exportfs -u "127.0.0.1:$W/m"; exportfs -f
	umount $W/m
}

mount -t tmpfs tmpfs $W/m; try tmpfs

truncate -s 64M $IMG; mkntfs -q -F -Q $IMG >/dev/null
mount -t ntfs3 -o loop $IMG $W/m; try ntfs3

truncate -s 64M $IMG; mkntfs -q -F -Q $IMG >/dev/null
ntfs-3g -o permissions,allow_other,streams_interface=xattr $IMG $W/m; try ntfs-3g

mount -t tmpfs tmpfs $W/under
bindfs -o allow_other $W/under $W/m; try bindfs

echo "=== $L done"
