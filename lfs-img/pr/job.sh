#!/bin/sh
# job.sh KIND ARGS...: 報告に載せる手順を ld1 で走らせ、中身と fsck を確かめる
H=$(cd "$(dirname "$0")" && pwd); K=$1; shift; O=/var/shm/out; mkdir -p $O /mnt; D=ld1; export D
say() { echo "T $*"; }
sysctl -n kern.version | head -1
. $H/../watch.sh; WT=${STUCK:-200}; watch
sh $H/$K.sh "$@" > $O/out 2>&1; kill $W; say $K $? $(wc -l < $O/out) lines; grep -vE 'records|bytes transf' $O/out | sort | uniq -c | sort -rn | cut -c1-150 | head -12
df -k /mnt | tail -1; sysctl vfs.lfs.stats 2>/dev/null | grep -E 'segs_reclaimed|cleanblocks'; ps -axo command | grep '[l]fs_clean'
# 後始末で止まったら、誰がどこで寝ているかを出す
( sleep 60; echo "T stuck after $K"; ps -axlww | grep -vE ' \[system\]|DK '
  for q in $(ps -axo pid,ppid,command | awk '/syncw|umount|lfs_clean|cksum|sync$/ && !/awk/ {print $1}'); do echo "T bt $q"; echo "bt/t 0t$q" | timeout 20 crash; done
  for a in $(echo ps | timeout 20 crash | grep -E 'lfs' | grep -oE 'ffff[0-9a-f]{12}'); do echo "T bt $a"; echo "bt/a $a" | timeout 20 crash; done
  dmesg | tail -5; echo CRASHNOW ) > /dev/console 2>&1 & W=$!
(cd /mnt && find . -type f | sort | xargs cksum) > $O/sum1
umount /mnt; say umount $?
mount -t lfs -r /dev/${D}d /mnt; say mount $?; (cd /mnt && find . -type f | sort | xargs cksum) > $O/sum2; umount /mnt
cmp $O/sum1 $O/sum2 && say same $(wc -l < $O/sum1) files
for f in /sbin/fsck_lfs /k/fsck.*; do [ -x $f ] || continue
	$f -n -f /dev/r${D}d > $O/fsck 2>&1; say $f exit $?; grep -vE '^\*\*|^$' $O/fsck | head -5; done
kill $W 2>/dev/null
