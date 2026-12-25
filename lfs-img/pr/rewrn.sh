# rewrn.sh PERCENT NEWFSARGS...  LFCNREWRITEFILE only: no cleaner, no other writers
p=$1; shift; newfs_lfs -F "$@" /dev/r${D}d; mount -t lfs -o -n /dev/${D}d /mnt
n=$(df -m /mnt | awk -v p=$p 'NR == 2 { print int($2 * p / 100) }')
mkdir /mnt/a; for i in $(jot $n); do dd if=/dev/zero of=/mnt/a/$i bs=64k count=16; done; sync; df -k /mnt | tail -1
/k/rewr /mnt/a 30 2>&1 | sed 's/^/T rewr /' > /dev/console
