# inoa.sh: 無い inode の番号で LFCNREWRITEFILE を呼び、空きの page の数を前後で比べる
newfs_lfs -F "$@" /dev/r${D}d; mount -t lfs -o -n /dev/${D}d /mnt
u() { echo "T inoa $1: $(vmstat -s | grep 'pages free$')" > /dev/console; }
u before; /k/rewr -l /mnt 10000 2>&1 | sed 's/^/T inoa /' > /dev/console; u after
/k/rewr -s /mnt 10000 2>&1 | sed 's/^/T inoa segs /' > /dev/console; u after-segs
