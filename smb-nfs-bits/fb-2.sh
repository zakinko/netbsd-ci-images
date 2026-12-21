#!/bin/sh
# FreeBSD: what Samba left in the ACLs, through acl(2) and on disk.
set -x
D=/var/tmp/sb; O=$D/out; cd $D
for f in /t/fs/samba-*; do getfacl -n $f; done
pkill smbd; sleep 2
zpool export t && zpool import -d $D t || exit 1
sh ./zdbscan-ozfs.sh t t/fs fbsd $O 2>&1 | tee $O/zdbscan-fbsd.txt
grep -E 'mapped|aceMask|mask' $O/samba.log* | head -100
