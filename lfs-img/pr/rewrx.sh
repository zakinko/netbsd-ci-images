# rewrx.sh N NEWFSARGS...  the steps of the report about LFCNREWRITEFILE, with N files
n=$1; shift
newfs_lfs -F "$@" /dev/r${D}d
mount -t lfs -o -n /dev/${D}d /mnt
mkdir /mnt/a
for i in $(jot $n); do dd if=/dev/zero of=/mnt/a/$i bs=64k count=16; done
sync; df -k /mnt | tail -1
ls -i /mnt/a | awk '{ print $1 }' | xargs /k/rewrite /mnt 2>&1 | sed 's/inode [0-9]*/inode N/' | sort | uniq -c > /dev/console
echo "T rewrx done" > /dev/console
