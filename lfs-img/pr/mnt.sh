# mnt.sh NEWFSARGS...  作って mount する事を繰り返す
say() { echo "T $*" > /dev/console; }
for i in $(jot ${N:-12}); do
	newfs_lfs -F "$@" /dev/r${D}d > /var/shm/nf 2>&1 || { say newfs failed; tail -2 /var/shm/nf > /dev/console; break; }
	mount_lfs -n /dev/${D}d /mnt || { say mount $i failed; continue; }
	for j in $(jot 60); do echo $j > /mnt/$j; done; dd if=/dev/zero of=/mnt/b bs=64k count=100 2>/dev/null; umount /mnt || say umount $i failed
	mount_lfs -n /dev/${D}d /mnt || { say second mount $i failed; continue; }
	rm /mnt/?5; umount /mnt; say round $i
done
