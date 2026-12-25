#!/bin/sh
# guest の中で root として走る: race.sh <名前> <回数> [<仕事の数> <program>:<case> ...]
# fs/vfs の test を繰り返し、結果を数える。省くと t_renamerace の puffs_renamerace_cycle だけ。
# 0 と expected は印のとおり、signal 13 は test が child の死より先に SIGPIPE で落ちた時。
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
cd /usr/tests/fs/vfs || exit 1
V=$1; N=$2; B=${3:-3}; [ $# -gt 3 ] && shift 3 || set -- t_renamerace:puffs_renamerace_cycle
W=/var/race; i=0
# 時機をずらすため、CPU を取り合う仕事を一緒に走らせる
L=; j=0; while [ $j -lt $B ]; do j=$((j + 1)); (while :; do :; done) & L="$L $!"; done
while [ $i -lt $N ]; do
	for t in "$@"; do
		p=${t%%:*}; c=${t#*:}
		rm -rf $W; mkdir -p $W/w; (cd $W/w && /usr/tests/fs/vfs/$p -r $W/r -s /usr/tests/fs/vfs $c > $W/o 2>&1); s=$?
		r=$(head -1 $W/r 2>/dev/null | sed 's/[0-9]\{6,\}/T/g' | cut -c1-110); a=$(grep -c 'assertion "dfd" failed' $W/o); q=$(grep -c 'readshovel write' $W/o)
		echo "RACE $V load $B $c status $s dfd $a pipe $q result ${r:-none}"
	done; i=$((i + 1))
done | sort | uniq -c
[ -z "$L" ] || kill $L
