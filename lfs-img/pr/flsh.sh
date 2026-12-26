# flsh.sh LOWATER WRITERS NEWFSARGS...  many files with a dirty indirect block, and little room for buffers
l=$1; w=$2; shift 2
sysctl -w vm.bufmem_lowater=$l; sysctl vm.bufmem_hiwater vm.bufmem
newfs_lfs -F "$@" /dev/r${D}d
mount -t lfs /dev/${D}d /mnt
mkdir /mnt/a
for i in $(jot 60); do dd if=/dev/zero of=/mnt/a/$i bs=64k count=16; done
sync; df -k /mnt | tail -1
for p in $(jot $w); do
	for r in $(jot 40); do
		for i in $(jot 60); do
			dd if=/dev/zero of=/mnt/a/$i bs=8k count=1 seek=$((20 + (r + p * 25) % 100)) conv=notrunc
		done
	done &
done 2> /dev/null
wait
echo "T flsh done" > /dev/console
