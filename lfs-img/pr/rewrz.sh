# rewrz.sh N NEWFSARGS...  LFCNREWRITEFILE over and over for N files, with the cleaner and someone who writes
n=$1; shift
newfs_lfs -F "$@" /dev/r${D}d
mount -t lfs /dev/${D}d /mnt
mkdir /mnt/a /mnt/b
for i in $(jot $n); do dd if=/dev/zero of=/mnt/a/$i bs=64k count=16; done
sync; df -k /mnt | tail -1
while :; do
	for i in $(jot 40); do dd if=/dev/zero of=/mnt/b/$i bs=8k count=4; done
	sync
done 2>/dev/null & w=$!
end=$(($(date +%s) + 60))
while [ $(date +%s) -lt $end ]; do
	for i in $(jot 50); do ls -i /mnt/a; done | awk '{ print $1 }' | xargs /k/rewrite /mnt
done > /dev/null 2>&1
kill $w; wait; sync; echo "T rewrz done" > /dev/console
