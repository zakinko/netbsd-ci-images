# dircwd.sh  中に居る者の在る directory を消し、古い cleaner に掃除させる
[ "$1" != -u ] || shift
newfs_lfs -F "$@" /dev/r${D}d; mount_lfs -n /dev/${D}d /mnt
for n in $(jot 12); do mkdir /mnt/d$n; for i in $(jot 300); do : > /mnt/d$n/a-name-that-is-long-enough-to-fill-a-few-blocks-$i; done; dd if=/dev/zero of=/mnt/p$n bs=64k count=12; sync; done
umount /mnt; mount_lfs -n /dev/${D}d /mnt
for n in $(jot 12); do (cd /mnt/d$n && exec sleep 60) & P="$P $!"; done; sleep 1
for n in $(jot 12); do rm -r /mnt/d$n; rm /mnt/p$n; done; sync
/libexec/lfs_cleanerd -n 4 /mnt &
for i in $(jot 30); do dd if=/dev/zero of=/mnt/w$((i % 5)) bs=64k count=10; sync; sleep 1; done
kill $P; sleep 2; sync
