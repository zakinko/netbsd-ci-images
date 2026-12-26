# rewrz.sh N NEWFSARGS...  LFCNREWRITEFILE over and over for N files, with the cleaner and someone who writes
n=$1; shift
newfs_lfs -F "$@" /dev/r${D}d
mount -t lfs /dev/${D}d /mnt
mkdir /mnt/a /mnt/b
for i in $(jot $n); do dd if=/dev/zero of=/mnt/a/$i bs=64k count=16; done
sync; df -k /mnt | tail -1
[ ! -x /k/segs ] || { /k/segs /mnt ${SEGT:-20 5 5 30} > /dev/console 2>&1 & }
while :; do
	for i in $(jot 40); do dd if=/dev/zero of=/mnt/b/$i bs=8k count=4; done
	sync
done 2>/dev/null & w=$!
/k/loop /mnt 60 $(ls -i /mnt/a | awk '{ print $1 }')
kill $w; wait; sync; echo "T rewrz done" > /dev/console
