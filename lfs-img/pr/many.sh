newfs_lfs -F "$@" /dev/r${D}d || exit
mount -t lfs /dev/${D}d /mnt
for d in $(jot 70); do mkdir /mnt/d$d; (cd /mnt/d$d; jot 1000 | xargs touch); done
sync
