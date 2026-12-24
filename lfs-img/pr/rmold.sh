# root は read-only のまま。/libexec を写して古い cleaner に替え、上に被せる
cp -Rp /libexec /var/shm/le; cp /k/lfs_cleanerd.11 /var/shm/le/lfs_cleanerd
mount -t null /var/shm/le /libexec; cmp /k/lfs_cleanerd.11 /libexec/lfs_cleanerd && echo "T old cleaner in place"
exec sh /lfs-img/pr/rm.sh -u "$@"
