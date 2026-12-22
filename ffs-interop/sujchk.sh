#!/bin/sh
# FreeBSD で走る: NetBSD の fsck_ffs が journal で直した image を検査し、
# FreeBSD の fsck が直した物 (ref) と file の中身と mode と link 数を比べる。
tree() { (cd /mnt && find . -path ./.sujournal -prune -o -exec stat -f '%N %p %l %u %g %z' {} + | sort; find . -type f ! -name .sujournal | sort | xargs sha256) 2>&1; }
for i in res/*.img; do
	n=$(basename $i .img); s=$(echo $n | cut -c1-3); S=$(cat suj/$s.sec); gunzip -c suj/$s.ref.gz > ref
	m=$(mdconfig -a -t vnode -S $S -f $i); r=$(mdconfig -a -t vnode -S $S -f ref)
	fsck_ffs -fn /dev/$m > o 2>&1; x=$?; fsck_ffs -fn /dev/$r > p 2>&1; y=$?
	echo "F $n sec $S fsck -fn $x ref $y: $(grep -vE '^\*\*|files,|^$' o | head -3 | tr '\n' ';') / $(grep -vE '^\*\*|files,|^$' p | head -3 | tr '\n' ';')"
	mount -r /dev/$r /mnt && { tree > tr; umount /mnt; }
	mount /dev/$m /mnt && { tree > tm; cp -R /etc /mnt/after; rm -rf /mnt/w1; umount /mnt; } || echo "F $n mount 失敗"
	cmp -s tr tm && echo "F $n tree 同じ ($(wc -l < tm | tr -d ' ') 行)" || { echo "F $n TREE 違う"; diff tr tm | head -6; }
	fsck_ffs -fn /dev/$m > o 2>&1; echo "F $n 使った後の fsck -fn $? $(grep -vE '^\*\*|files,|^$' o | head -3 | tr '\n' ';')"
	mdconfig -d -u $m; mdconfig -d -u $r; rm -f ref $i
done
