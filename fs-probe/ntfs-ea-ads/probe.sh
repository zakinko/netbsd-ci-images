#!/bin/bash
# NTFS の EA と ADS が Linux (ntfs3 / ntfs-3g) と nfsd からどう見えるかを測る。root で走らせる。
set -u
H=$(dirname $(readlink -f $0))
W=/var/tmp/w; mkdir -p $W
IMG=$W/ntfs.img; M=/mnt/n; mkdir -p $M /mnt/c
say() { echo; echo "=== $*"; }
run() { echo "\$ $*"; "$@" 2>&1; echo "[rc=$?]"; }
asu() { echo "\$ (tuser) $*"; sudo -u tuser "$@" 2>&1; echo "[rc=$?]"; }
attrs() { echo "--- ntfsinfo $1"; ntfsinfo -F "$1" $IMG 2>&1 | grep -E "Dumping attribute|Attribute name|Attribute flags|EA|Data size|Value length" | sed 's/^/    /'; }
fresh() { umount $M 2>/dev/null; rm -f $IMG; truncate -s 64M $IMG; mkntfs -q -F -Q $IMG >/dev/null; }
hexof() { xxd -p "$1" | tr -d '\n'; }
id tuser >/dev/null 2>&1 || useradd -u 2001 -M tuser
uname -r; ntfs-3g --version 2>&1 | head -1; modinfo ntfs3 2>&1 | grep -E '^(filename|vermagic)'
# FILE_FULL_EA_INFORMATION: next=0x14 flags=0 namelen=5 valuelen=3 "EANAM\0" "val", padded to 20
# (ntfs-3g ea.c ntfs_ea_inconsistent() refuses next=0 even on the last entry)
printf '\x14\x00\x00\x00\x00\x05\x03\x00EANAM\x00val\x00\x00\x00' > $W/ea.bin
python3 $H/mksd.py $W/sd-ea 0x18      # FILE_READ_EA|FILE_WRITE_EA
python3 $H/mksd.py $W/sd-data 0x3     # FILE_READ_DATA|FILE_WRITE_DATA
python3 $H/mksd.py $W/sd-none 0

say "1. ntfs3: user.* xattr はどこに入るか"
fresh; run mount -t ntfs3 -o loop $IMG $M
echo data > $M/f
run setfattr -n user.foo -v bar $M/f
run getfattr -d -m - $M/f
run getfattr -n system.ntfs_attrib -e hex $M/f
run getfattr -n system.ntfs_security -e hex $M/f
run getfattr -n system.dos_attrib -e hex $M/f
run sh -c "cat $M/f:s1"
run sh -c "echo x > $M/f:s1"
run ls -la $M
umount $M; attrs /f

say "1b. ntfs-3g の三つの streams_interface で、ntfs3 の作った EA を見る"
for si in xattr windows none; do
  run ntfs-3g -o streams_interface=$si $IMG $M
  run getfattr -d -m - $M/f
  run getfattr -n system.ntfs_ea -e hex $M/f
  run getfattr -n user.foo $M/f
  umount $M
done

say "1c. ntfs-3g が作る user.* と ADS"
fresh
run ntfs-3g -o streams_interface=xattr $IMG $M
echo data > $M/g
run setfattr -n user.viaxattr -v v1 $M/g
run getfattr -d -m - $M/g
umount $M
run ntfs-3g -o streams_interface=windows $IMG $M
run sh -c "echo adsdata > $M/g:winads"
run sh -c "cat $M/g:winads"
run sh -c "cat $M/g:viaxattr"
run getfattr -d -m - $M/g
umount $M; attrs /g
say "1d. ntfs-3g の system.ntfs_ea で生の EA を書く"
run ntfs-3g $IMG $M
run setfattr -n system.ntfs_ea -v 0x$(hexof $W/ea.bin) $M/g
run getfattr -n system.ntfs_ea -e hex $M/g
run getfattr -d -m - $M/g
umount $M; attrs /g
say "1e. ntfs3 から、ntfs-3g が作った ADS と EA を見る"
run mount -t ntfs3 -o loop $IMG $M
run getfattr -d -m - $M/g
run getfattr -n user.EANAM $M/g
run getfattr -n user.eanam $M/g
run getfattr -n user.winads $M/g
run sh -c "cat $M/g:winads"
run ls -la $M
umount $M

say "2. 権限: SD で Everyone に DENY を置き、tuser (uid 2001) から触る"
fresh
run ntfs-3g -o streams_interface=windows $IMG $M
for n in ea data none; do echo data > $M/$n; echo ads > $M/$n:s; done
umount $M
run ntfs-3g -o streams_interface=xattr $IMG $M
for n in ea data none; do run setfattr -n user.x -v 1 $M/$n; done
umount $M
run ntfs-3g $IMG $M
for n in ea data none; do
  run setfattr -n system.ntfs_ea -v 0x$(hexof $W/ea.bin) $M/$n
  run setfattr -n system.ntfs_acl -v 0x$(hexof $W/sd-$n) $M/$n
  run getfattr -n system.ntfs_acl -e hex $M/$n
  run getfattr -n system.ntfs_ea -e hex $M/$n
done
umount $M
chmod 755 /mnt
for opts in "permissions,allow_other,streams_interface=windows" "permissions,allow_other,streams_interface=xattr" "acl,allow_other,streams_interface=xattr" "allow_other,streams_interface=xattr"; do
  say "2a. ntfs-3g -o $opts"
  run ntfs-3g -o $opts $IMG $M
  run ls -la $M
  for n in ea data none; do
    echo "## $n"
    asu cat $M/$n
    asu sh -c "echo w >> $M/$n"
    asu getfattr -d -m - $M/$n
    asu getfattr -n user.x $M/$n
    asu setfattr -n user.y -v 2 $M/$n
    asu getfattr -n system.ntfs_ea -e hex $M/$n
    asu sh -c "cat $M/$n:s"
    run getfattr -n system.posix_acl_access $M/$n
  done
  umount $M
done
for opts in "" "acl" "uid=0,gid=0,umask=0"; do
  say "2b. ntfs3 -o loop${opts:+,$opts}"
  run mount -t ntfs3 -o loop${opts:+,$opts} $IMG $M
  run ls -la $M
  for n in ea data none; do
    echo "## $n"
    asu cat $M/$n
    asu sh -c "echo w >> $M/$n"
    asu getfattr -d -m - $M/$n
    asu getfattr -n user.EANAM $M/$n
    asu setfattr -n user.y -v 2 $M/$n
    asu getfattr -n system.ntfs_security -e hex $M/$n
  done
  umount $M
done

say "3. nfsd で export して NFSv4.2 で mount"
nfsexp() {	# label mountcmd...
  local l=$1; shift
  fresh
  ntfs-3g -o streams_interface=windows $IMG $M
  echo data > $M/f; echo ads > $M/f:s; echo data > $M/plain
  umount $M
  ntfs-3g -o streams_interface=xattr $IMG $M
  setfattr -n user.x -v 1 $M/f; setfattr -n user.x -v 1 $M/plain
  umount $M
  ntfs-3g $IMG $M
  setfattr -n system.ntfs_ea -v 0x$(hexof $W/ea.bin) $M/f
  setfattr -n system.ntfs_acl -v 0x$(hexof $W/sd-ea) $M/f
  umount $M
  say "3-$l: $*"
  run "$@"
  run exportfs -o rw,no_root_squash,fsid=77,no_subtree_check,sync "*:$M"
  run exportfs -v
  run mount -t nfs -o vers=4.2 127.0.0.1:$M /mnt/c
  run grep /mnt/c /proc/mounts
  for n in f plain; do
    echo "## $n"
    run ls -la /mnt/c/$n
    run getfattr -d -m - /mnt/c/$n
    run getfattr -n user.x /mnt/c/$n
    run getfattr -n user.EANAM /mnt/c/$n
    run setfattr -n user.nfs -v fromclient /mnt/c/$n
    run getfattr -n user.nfs /mnt/c/$n
    asu getfattr -n user.x /mnt/c/$n
    asu setfattr -n user.t -v 1 /mnt/c/$n
    asu cat /mnt/c/$n
    run nfs4_getfacl /mnt/c/$n
  done
  run grep -E '^proc4ops' /proc/net/rpc/nfsd
  umount /mnt/c; exportfs -ua; exportfs -f; systemctl restart nfs-server; sleep 2; run umount $M
  attrs /f; attrs /plain
}
nfsexp ntfs3 mount -t ntfs3 -o loop $IMG $M
nfsexp ntfs3acl mount -t ntfs3 -o loop,acl $IMG $M
nfsexp ntfs3g ntfs-3g -o permissions,allow_other,streams_interface=xattr $IMG $M
nfsexp ntfs3g-win ntfs-3g -o permissions,allow_other,streams_interface=windows $IMG $M
say "end"
