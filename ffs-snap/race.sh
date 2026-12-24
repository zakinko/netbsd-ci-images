#!/bin/sh
# guest の中で root として走る: race.sh <名前> <回数>: t_renamerace の puffs_renamerace_cycle だけを繰り返し、結果を数える。
# 0 と expected は印のとおり、signal 13 は test が child の死より先に SIGPIPE で落ちた時。
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
cd /usr/tests/fs/vfs || exit 1
W=/var/race; i=0
# 時機をずらすため、CPU を取り合う仕事を一緒に走らせる
L=; for j in 1 2 3; do (while :; do :; done) & L="$L $!"; done
while [ $i -lt $2 ]; do
	rm -rf $W; mkdir -p $W/w; (cd $W/w && /usr/tests/fs/vfs/t_renamerace -r $W/r -s /usr/tests/fs/vfs puffs_renamerace_cycle > $W/o 2>&1); s=$?
	r=$(head -1 $W/r 2>/dev/null | cut -c1-60); a=$(grep -c 'assertion "dfd" failed' $W/o); q=$(grep -c 'readshovel write' $W/o)
	echo "RACE $1 status $s dfd $a pipe $q result ${r:-none}"; i=$((i + 1))
done | sort | uniq -c
kill $L
