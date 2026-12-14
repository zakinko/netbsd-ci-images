#!/bin/sh
# FreeBSD 15.0 で UFS1 (と対照の UFS2) を作り、2038 年より後と 1970 年より
# 前の日付を touch で付ける。fbout/fb-ufs{1,2}.img と、FreeBSD 自身が見た
# 日付 fbout/fbsd-made.txt を置く。
export TZ=UTC
mkdir -p fbout
out=fbout/fbsd-made.txt; : > $out
note() { printf '%s\n' "$*" | tee -a $out; }
note "# $(uname -sr) now $(date -u +%FT%T)"
# 名前は付けた日付。1969 は 1969-12-31T23:59:59 (-1)、2038 は 2^31、
# 2106 は 2^32 - 1。
set -- 1901:190112140000 1960:196001010000 1969:196912312359.59 \
    1970:197001020000 2026:202601010000 2038:203801190314.08 \
    2040:204001010000 2100:210001010000 2106:210602070628.15
for v in 1 2; do
	i=fbout/fb-ufs$v.img
	truncate -s 64m $i
	md=$(mdconfig -a -t vnode -f $i)
	newfs -O $v -U /dev/$md > /dev/null
	mount /dev/$md /mnt
	for f in "$@"; do
		touch -t ${f#*:} /mnt/t${f%%:*} 2>&1 | tee -a $out
	done
	for f in "$@"; do n=${f%%:*}; note "ufs$v cached t$n $(stat -f '%m %Sm' -t %FT%T /mnt/t$n)"; done
	umount /mnt
	# 読み直す。UFS1 では inode を読み込むとき、今より先の日付を今に
	# 書き換える (ffs_oldfscompat_inode_read)。ro なので disk には書かない。
	mount -o ro /dev/$md /mnt
	for f in "$@"; do n=${f%%:*}; note "ufs$v reread t$n $(stat -f '%m %Sm' -t %FT%T /mnt/t$n)"; done
	umount /mnt
	fsck_ffs -fn /dev/$md > f.txt 2>&1; note "ufs$v fsck exit $? $(grep -vE '^\*\*|^$|files,' f.txt | head -3 | tr '\n' ';')"
	mdconfig -d -u $md
done
