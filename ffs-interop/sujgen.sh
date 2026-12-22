#!/bin/sh
# FreeBSD で走る: SU+J の fs を使っている最中に書き込みを止め (gnop)、
# その時点の image を suj/s<番号>.img に、FreeBSD の fsck -p が journal で直した物を
# suj/s<番号>.ref に置く。
set -u
kldload geom_nop 2> /dev/null; sysctl kern.geom.debugflags=0 > /dev/null
mkdir -p suj; cd suj
load() {	# 種 作業 の組み合わせ。/mnt の下だけを触る
	s=$1; d=/mnt/w$s; mkdir $d; i=0
	while :; do
		i=$((i + 1)); j=$((i % 7))
		mkdir -p $d/a$j/b/c/d || return
		yes "$s $i data" | dd of=$d/a$j/f$i iflag=fullblock bs=$((1000 + i * 137 % 50000)) count=$((1 + i % 5)) 2> /dev/null || return
		yes "$s $i big" | dd iflag=fullblock of=$d/big$j bs=32k count=$((20 + i % 40)) 2> /dev/null
		truncate -s $((i * 7919 % 900000)) $d/big$j
		echo more >> $d/a$j/f$((i > 3 ? i - 3 : i))
		ln $d/a$j/f$i $d/ln$i; mv $d/ln$i $d/a$j/b/mv$i; ln -s f$i $d/a$j/sl$i
		[ $((i % 3)) != 0 ] || rm -f $d/a$j/f$((i - 2)) $d/a$(((i - 1) % 7))/f$((i - 1))
		[ $((i % 5)) != 0 ] || mv $d/a$j $d/a$j.x && [ -d $d/a$j.x ] && rm -rf $d/a$j.x
		[ $((i % 11)) != 0 ] || fsync $d/big$j
		[ $((i % 13)) != 0 ] || { (exec 3<> $d/open$i; yes open | dd iflag=fullblock bs=32k count=30 >&3 2> /dev/null; rm $d/open$i; sleep 30) & }
		[ $((i % 17)) != 0 ] || sync
	done
}
n=0
set -- "2 32768 4096 512" "2 16384 2048 512" "2 65536 8192 4096" "2 4096 512 512" "1 16384 2048 512" "1 32768 4096 512" "2 32768 4096 4096" "2 8192 8192 512"
for r in 1 2 3; do for p in "$@"; do
	n=$((n + 1)); t=$(printf %02d $n); echo "$p" > a; read v b f S < a
	m=$(mdconfig -a -t malloc -s 96m -S $S)
	newfs -O$v -U -j -b $b -f $f -i 4096 /dev/$m > nf 2>&1 || { echo "J s$t newfs 失敗 ($p): $(tail -1 nf)"; mdconfig -d -u $m; continue; }
	cp -R /etc /tmp/seed 2> /dev/null
	gnop create /dev/$m; mount /dev/$m.nop /mnt || { echo "J s$t mount 失敗"; continue; }
	cp -R /etc /mnt/etc; [ $r != 2 ] || sync
	(load 1 2> /dev/null) & p1=$!; (load 2 2> /dev/null) & p2=$!
	sleep $((4 * r + n % 9))
	gnop configure -r 0 -w 100 -e 6 $m.nop
	sleep 1; kill $p1 $p2 2> /dev/null; pkill sleep; sleep 1
	timeout 60 umount -f /mnt || echo "J s$t umount $?"
	gnop destroy -f $m.nop
	dd if=/dev/$m of=s$t.img bs=1m 2> /dev/null; mdconfig -d -u $m
	echo $S > s$t.sec; cp s$t.img s$t.ref
	m=$(mdconfig -a -t vnode -S $S -f s$t.ref)
	fsck_ffs -p /dev/$m > s$t.log 2>&1; x=$?
	fsck_ffs -fn /dev/$m > s$t.full 2>&1; y=$?
	echo "J s$t UFS$v $b/$f sec$S fsck -p $x, 全検査 $y: $(grep -c 'journal records' s$t.log) $(grep 'journal records\|Freed\|INCONS' s$t.log | tr '\n' ' ') / $(grep -vE '^\*\*|files,|^$' s$t.full | head -3 | tr '\n' ' ')"
	mdconfig -d -u $m; gzip -1 s$t.img s$t.ref
done; done
rm -f a nf; ls -l
