# rewr.sh PERCENT NEWFSARGS...  segment の少ない volume で、書きながら LFCNREWRITEFILE を繰り返す
p=$1; shift; newfs_lfs -F "$@" /dev/r${D}d; mount -t lfs /dev/${D}d /mnt
n=$(df -m /mnt | awk -v p=$p 'NR == 2 { print int($2 * p / 100) }')
mkdir /mnt/a /mnt/b; for i in $(jot $n); do dd if=/dev/zero of=/mnt/a/$i bs=64k count=16; done; sync; df -k /mnt | tail -1
(while :; do for i in $(jot 40); do dd if=/dev/zero of=/mnt/b/$i bs=8k count=4 2>/dev/null; done; sync; done) & w=$!
/k/rewr /mnt/a 60 2>&1 | sed 's/^/T rewr /' > /dev/console; kill $w; wait
sync; echo "T rewr synced" > /dev/console
