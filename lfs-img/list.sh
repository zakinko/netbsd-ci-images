#!/bin/sh
# list.sh DIR: DIR の下の全部を一行ずつ出す。
cd "$1" || exit 1
find . -exec stat -f 'S|%N|%Xp|%l|%u|%g|%z|%.9Fa|%.9Fm|%.9Fc|%i|%b|%Hr,%Lr|%Y' {} + | LC_ALL=C sort
find . -type f -size -140000 -exec cksum -a sha256 {} + | sed 's/^/H|/' | LC_ALL=C sort
find . -type f -size +139999 | while read -r f; do
	b=$(($(stat -f %z "$f") / 1048576 - 1))
	echo "T|$f|$b|$(dd if="$f" bs=1048576 skip=$b 2>/dev/null | cksum -a sha256)"
done
df -k . | tail -1 | awk '{ print "D|" $2 "|" $3 "|" $4 }'
