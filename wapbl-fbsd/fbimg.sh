#!/bin/sh
# FreeBSD で走る: SU+J の試験に使う image を img/ に足す。
set -e
mk() {	# name size newfs の引数
	n=$1; s=$2; shift 2
	truncate -s $s img/$n.img; m=$(mdconfig -a -t vnode -f img/$n.img)
	newfs "$@" /dev/$m > /dev/null
	mount /dev/$m /mnt; mkdir /mnt/seed; cp -R /etc /mnt/seed/
}
fl() { dumpfs /dev/$m | grep -E '^flags' | sed "s/^/J $1 /"; }
# soft updates だけの UFS2
mk su2 96m -O2 -U; umount /mnt; fl su2; mdconfig -d -u $m
# tunefs -n disable: soft updates をわざと切り、FS_SUJ が残るか
mk off 128m -O2 -U -j; umount /mnt; fl off-before
tunefs -n disable /dev/$m 2>&1 | sed 's/^/J off tunefs | /'
fl off; mount /dev/$m /mnt; mount | grep ' /mnt ' | sed 's/^/J off mounted | /'
echo x > /mnt/seed/x; umount /mnt; fl off-after
./sbf img/off.img | grep -E '^(flags|clean)' | tr '\n' ' ' | sed 's/^/J off sbf /'; echo
mdconfig -d -u $m
# FreeBSD が書いている最中の写し: 生きた journal を持つ SU+J
mk live 128m -O2 -U -j
i=0; while [ $i -lt 3000 ]; do mkdir /mnt/seed/d$i; echo $i > /mnt/seed/d$i/f; [ $((i % 3)) = 0 ] && rm -rf /mnt/seed/d$((i / 2)); i=$((i + 1)); done
cp img/live.img img/sjc.img; umount /mnt; mdconfig -d -u $m; rm img/live.img
# 対照: この写しは FreeBSD の fsck -p が journal から直す
cp img/sjc.img c.img; m=$(mdconfig -a -t vnode -f c.img); fl sjc
r=0; fsck_ffs -p /dev/$m > n.txt 2>&1 || r=$?
head -12 n.txt | sed 's/^/J sjc -p | /'; echo "J sjc fsck -p exit $r"
r=0; fsck_ffs -fn /dev/$m > n.txt 2>&1 || r=$?; echo "J sjc fsck -fn exit $r $(grep -vE '^\*\*|files,|^$' n.txt | head -3 | tr '\n' ';')"
mdconfig -d -u $m; rm c.img
# soft updates だけで落ち、fsck の前に rw で mount された形 (FS_UNCLEAN が残る)
mk un 96m -O2 -U; i=0; while [ $i -lt 300 ]; do mkdir /mnt/seed/d$i; i=$((i + 1)); done
cp img/un.img img/uncl.img; umount /mnt; mdconfig -d -u $m; rm img/un.img
m=$(mdconfig -a -t vnode -f img/uncl.img); mount /dev/$m /mnt; umount /mnt; fl uncl
./sbf img/uncl.img | grep -E '^(flags|clean)' | tr '\n' ' ' | sed 's/^/J uncl sbf /'; echo; mdconfig -d -u $m
