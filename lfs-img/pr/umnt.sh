# umnt.sh N NEWFSARGS...  unmount a fairly full volume right after somebody wrote to it, ten times
n=$1; shift
newfs_lfs -F "$@" /dev/r${D}d
mount -t lfs /dev/${D}d /mnt
mkdir /mnt/a
for i in $(jot $n); do dd if=/dev/zero of=/mnt/a/$i bs=64k count=16; done
sync; df -k /mnt | tail -1
for r in $(jot 10); do
	for i in $(jot $((n / 2)) $((r % 2 + 1)) - 2); do
		dd if=/dev/zero of=/mnt/a/$i bs=64k count=16 conv=notrunc
	done
	umount /mnt
	echo "T umnt $r" > /dev/console
	mount -t lfs /dev/${D}d /mnt || exit
done
