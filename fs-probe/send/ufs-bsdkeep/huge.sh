# Inside the VM: write to files in all the directories of a very large fs
P=$(cd "$(dirname "$0")" && pwd); M=/run/ufs-m; mkdir -p $M
t() { echo "S $(cut -d' ' -f1 /proc/uptime) $*"; }
t start; mount -t ufs -o ufstype=ufs2 /dev/vda $M || exit 1
t "mounted $(awk -v m=$M '$2 == m { print substr($4, 1, 2) }' /proc/mounts)"
for d in $M/h*; do
	printf 'over' | dd of=$d/f bs=1 seek=20000 conv=notrunc 2> /dev/null	# a copy
	unlink $d/g; truncate -s 100 $d/t	# taken, and a copy of the tail
	mkdir $d/n; head -c 100000 /dev/urandom > $d/n/x; echo more >> $d/f
done
t written; sync; t synced; (cd $M; find h* -type f -exec sha256sum {} + | sort) > $1/huge.sha
umount $M && t umounted; dmesg | grep -iE 'ufs|WARNING|BUG|KASAN' | grep -v 'Command line' | head -5 | sed 's/^/S   /'
