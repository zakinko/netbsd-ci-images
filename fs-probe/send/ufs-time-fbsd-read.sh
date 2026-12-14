#!/bin/sh
# Linux が書いた UFS1 を FreeBSD 15.0 で読む。時計は今のままと 2107 年の
# 二通り。今のままだと、今より先の日付は今と表示される
# (ffs_oldfscompat_inode_read)。ro で mount するので disk には書かない。
export TZ=UTC
out=fbread.txt; : > $out
note() { printf '%s\n' "$*" | tee -a $out; }
note "# $(uname -sr)"
for y in now 210701010000; do
	[ $y = now ] || date $y > /dev/null
	note "## clock $(date -u +%FT%T)"
	for g in lin/linux-*/linux-*.img.gz; do
		[ -e "$g" ] || continue
		gunzip -c $g > d.img
		n=$(basename $(dirname $g))/$(basename $g .img.gz)
		md=$(mdconfig -a -t vnode -f d.img)
		if mount -o ro /dev/$md /mnt; then
			for f in /mnt/w*; do note "$n ${f#/mnt/} $(stat -f '%m %Sm' -t %FT%T $f)"; done
			umount /mnt
		else
			note "$n mount failed"
		fi
		fsck_ffs -fn /dev/$md > f.txt 2>&1; note "$n fsck exit $? $(grep -vE '^\*\*|^$|files,' f.txt | head -3 | tr '\n' ';')"
		mdconfig -d -u $md
	done
done
