#!/bin/sh
# Runs inside the guest as root: atf.sh <label>
PATH=/sbin:/usr/sbin:/bin:/usr/bin:/usr/pkg/bin; export PATH
O=/root/p/atf-$1; mkdir -p $O
cd /usr/tests/fs/ffs || exit 1
if command -v atf-run >/dev/null 2>&1; then
	atf-run > $O/raw 2>&1
	atf-report -o ticker:$O/txt < $O/raw
	awk '/^(Failed test cases:|Summary for)/{f=1} f' $O/txt
	grep 'tc-end' $O/raw | sed -E 's/^tc-end: [0-9.]+, //' | sort
else
	cd /usr/tests && kyua test --results-file=$O/db fs/ffs > $O/txt 2>&1
	tail -6 $O/txt
	kyua report --results-file=$O/db --verbose 2>&1 | grep -E '^ *fs/ffs/.*->' | sort
fi
