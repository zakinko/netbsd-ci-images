#!/bin/sh
# OmniOS: read every file's ACL back with acl(2), across an export and
# import, then look at the disk with zdb and with a scan of the vdev.
# $1 is a label for the output files.
set -x
L=$1; D=/var/tmp/sb; O=$D/out; cd $D
ls -li /t/fs
for f in /t/fs/*; do ./om_ace get $f; done | grep -v 'flags 0x1000 ' > $O/get-$L-before.txt
zpool export t && zpool import -d $D t || exit 1
for f in /t/fs/*; do ./om_ace get $f; done | grep -v 'flags 0x1000 ' > $O/get-$L-after.txt
cat $O/get-$L-after.txt
diff $O/get-$L-before.txt $O/get-$L-after.txt && echo "same before and after export/import"
sync; zpool sync t 2>/dev/null; sleep 2
sh ./zdbscan.sh t t/fs $L $O 2>&1 | tee $O/zdbscan-$L.txt
# Second look: every everyone@ ACE header anywhere in the vdev, by mask.
zpool export t
./findace $D/vdev vdev > $O/vdevscan-$L.txt
awk '{print $NF}' $O/vdevscan-$L.txt | sort | uniq -c
# The pool goes to the FreeBSD job, exported.
mkdir -p $D/pool; gzip -c $D/vdev > $D/pool/pool.vdev.gz; ls -l $D/pool
