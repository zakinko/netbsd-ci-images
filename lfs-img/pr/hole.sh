# hole.sh [ffs] NEWFSARGS...  block の一部だけが在る page への書き込み。止まったら何をしていた所かを出す
# 一般の利用者にも出来る操作だけ。止まると SIGKILL も効かないので、親が見張る
FS=lfs; [ "$1" != ffs ] || { FS=ffs; shift; }
if [ $FS = ffs ]; then newfs -I "$@" /dev/r${D}d | tail -1; mount /dev/${D}d /mnt
else newfs_lfs -F "$@" /dev/r${D}d; mount_lfs -n /dev/${D}d /mnt; fi
say() { echo "T $*" > /dev/console; }
step() { # NAME CMD
	n=$1; sh -c "$2" 2>/var/shm/err & p=$!; i=0
	while kill -0 $p 2>/dev/null; do i=$((i + 1)); sleep 1
		if [ $i -gt 25 ]; then say "STUCK in: $n"; ps -axo pid,stat,wchan,time,command | grep -v ' \[system\]' | tail -5 > /dev/console; kill -9 $p; sleep 3; kill -0 $p 2>/dev/null && say "kill -9 does nothing"; sleep 45; echo CRASHNOW > /dev/console; sleep 20; fi; done
	wait $p || say "$n exit $? $(cat /var/shm/err)"
}
ext() { echo "dd if=/dev/null of=/mnt/$1 bs=1 seek=$2 2>/dev/null"; }
bad=0
want() { # FILE SIZE: 全部 0 で終わりだけ X
	{ dd if=/dev/zero bs=1 count=0 2>/dev/null; dd if=/dev/zero bs=$2 count=1 2>/dev/null; echo X; } | cmp -s - /mnt/$1 || { say "WRONG $1"; ls -ls /mnt/$1 > /dev/console; hexdump -C /mnt/$1 | head -6 > /dev/console; bad=1; }; }
for s in 100 512 1500 5000 8192 40000 477240; do
	step "extend a$s" "$(ext a$s $s)"; step "append to a$s" "echo X >> /mnt/a$s"; want a$s $s
	step "extend c$s" "$(ext c$s 20000000)"; step "cut c$s" "$(ext c$s $s)"; step "append to c$s" "echo X >> /mnt/c$s"; want c$s $s
done
step "extend h" "$(ext h 1000000)"
for o in 0 700 1024 4096 5000 9000 300000 300600; do step "write in the hole at $o" "echo X | dd of=/mnt/h bs=1 seek=$o conv=notrunc 2>/dev/null"; done
for o in 0 700 1024 4096 5000 9000 300000 300600; do [ "$(dd if=/mnt/h bs=1 skip=$o count=1 2>/dev/null)" = X ] || { say WRONG h $o; bad=1; }; done
cksum /mnt/* > /var/shm/c1
umount /mnt; mount -t $FS -o ro /dev/${D}d /mnt; cksum /mnt/* > /var/shm/c2; cmp /var/shm/c1 /var/shm/c2 && say same after mount $(wc -l < /var/shm/c1) files bad $bad
umount /mnt; fsck_$FS -n -f /dev/r${D}d > /var/shm/f 2>&1; say "fsck $?"; grep -vE '^\*\*|^$' /var/shm/f | head -12 > /dev/console
dmesg | grep '^\[.*TT' | sed 's/.*TT/TT/' | head -${TT:-60} > /dev/console
