#!/bin/sh
# ゲストの中で root として走る: atf.sh <label>
# ffs-ckhash/atf.sh と同じ四つに fs/vfs を足し、fs/vfs は ffslog (WAPBL) の
# 結果だけを並べる。atf-run が在ればそれ、無ければ kyua。
PATH=/sbin:/usr/sbin:/bin:/usr/bin:/usr/pkg/bin; export PATH
L=$1; O=/root/p/atf-$L; mkdir -p $O
for d in fs/ffs sbin/fsck_ffs sbin/newfs sbin/resize_ffs fs/vfs; do
	n=$(echo $d | tr / _)
	echo "== $L $d"
	if command -v atf-run > /dev/null 2>&1; then
		(cd /usr/tests/$d && atf-run > $O/$n.raw 2>&1)
		atf-report -o ticker:$O/$n.txt < $O/$n.raw
		awk '/^(Failed test cases:|Summary for)/{f=1} f' $O/$n.txt
		grep 'tc-end' $O/$n.raw | sed -E 's/^tc-end: [0-9.]+, //' | sort > $O/$n.list
	else
		(cd /usr/tests && kyua test --results-file=$O/$n.db $d > $O/$n.txt 2>&1)
		tail -6 $O/$n.txt
		kyua report --results-file=$O/$n.db --verbose 2>&1 | grep -E "^ *$d/.*->" | sed 's/^ *//' | sort > $O/$n.list
	fi
	echo "cases: $(wc -l < $O/$n.list)"
	if [ $d = fs/vfs ]; then
		echo "ffslog: $(grep -c ffslog_ $O/$n.list)"
		grep ffslog_ $O/$n.list | grep -vE 'passed|skipped' | head -30
	else
		grep -vE 'passed|skipped' $O/$n.list | head -20
	fi
done
