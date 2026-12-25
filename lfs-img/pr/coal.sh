# coal.sh mid|ext NEWFSARGS...  まとめ直し (LFCNREWRITEFILE) の後、その segment を cleaner に掃除させる
m=$1; shift
newfs_lfs -F "$@" /dev/r${D}d; mount -t lfs /dev/${D}d /mnt
for i in $(jot 12); do
	/k/coal /mnt 8 $m || echo "T coal failed" > /dev/console
	mkdir /mnt/k$i; mv /mnt/c* /mnt/k$i/
	dd if=/dev/zero of=/mnt/j$i bs=64k count=14; sync
done
rm /mnt/j*; sync
i=0; while [ $i -lt 30 ]; do i=$((i + 1)); dd if=/dev/zero of=/mnt/g bs=64k count=60; rm /mnt/g; sync; sleep 1; done
echo "T coal $m: $(sysctl vfs.lfs.stats | grep -E 'segs_reclaimed|cleanblocks' | tr '\n' ' ')" > /dev/console
dmesg | grep -i lfs | tail -5 > /dev/console
