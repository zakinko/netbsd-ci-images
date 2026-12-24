# cut.sh NEWFSARGS...  block の途中で縮めた file: fsck の block 数、もう一度 mount して読む、消す
say() { echo "T $*" > /dev/console; }
chk() { fsck_lfs -n -f /dev/r${D}d > /var/shm/f 2>&1; say "$1 fsck $?"; grep -vE '^\*\*|^$' /var/shm/f | head -${2:-10} > /dev/console; }
want() { dd if=/dev/zero bs=$2 count=1 2>/dev/null | tr '\0' "$3" | cmp -s - /mnt/$1 || { say "WRONG $1"; ls -ls /mnt/$1 > /dev/console; hexdump -C /mnt/$1 | head -6 > /dev/console; }; }
newfs_lfs -F "$@" /dev/r${D}d; mount_lfs -n /dev/${D}d /mnt
S='100 1024 1500 4096 5000 8191 8192 40000 90000 100001'
for s in $S; do
	dd if=/dev/zero bs=120000 count=1 2>/dev/null | tr '\0' x > /mnt/d$s	# 中身の在る file
	dd if=/dev/zero bs=120000 count=1 2>/dev/null | tr '\0' x > /mnt/n$s
	dd if=/dev/null of=/mnt/h$s bs=1 seek=20000000 2>/dev/null	# 穴
done; sync; sync
for s in $S; do for f in d n h; do dd if=/dev/null of=/mnt/$f$s bs=1 seek=$s 2>/dev/null; done; done
umount /mnt; chk cut; mount_lfs -n /dev/${D}d /mnt || say mount failed
for s in $S; do want d$s $s x; want n$s $s x; want h$s $s '\0'; done
for s in $S; do dd if=/dev/null of=/mnt/n$s bs=1 seek=$((s + 3000)) 2>/dev/null; dd if=/mnt/n$s bs=$s count=1 2>/dev/null | cmp -s - /mnt/d$s && [ "$(dd if=/mnt/n$s bs=1 skip=$s 2>/dev/null | tr -d '\0' | wc -c)" -eq 0 ] || say "WRONG grown n$s"; done
say read; umount /mnt; chk grown; mount_lfs -n /dev/${D}d /mnt
for s in $S; do rm /mnt/d$s; done; say removed; umount /mnt; chk removed; say cut done
