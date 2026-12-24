mount -uw /
cp /k/lfs_cleanerd.11 /libexec/lfs_cleanerd
exec sh /lfs-img/pr/rm.sh -u "$@"
