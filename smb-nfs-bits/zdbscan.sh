#!/bin/sh
# zdbscan.sh pool dataset label out: read every L0 block of the
# dataset's meta-dnode with zdb -R (illumos: vdev:offset:psize:dr, zdb
# guesses the decompression) and look for everyone@ ACEs.
pool=$1 ds=$2 label=$3 out=${4:-.}
zdb -ddddd "$ds" 0 > "$out/zdb-mdn-$label.txt" 2>&1
awk '$2 == "L0" && $4 ~ /L\/[0-9a-fA-F]+P$/ {
	split($3, v, ":"); s = $4; sub(/^.*\//, "", s); sub(/P$/, "", s)
	print v[1] ":" v[2] ":" s
}' "$out/zdb-mdn-$label.txt" | sort -u | while read -r spec; do
	zdb -R "$pool" "$spec:dr" > "$out/blk.bin" 2>> "$out/zdbR-$label.err"
	[ -s "$out/blk.bin" ] ||
	    zdb -R "$pool" "$spec:r" > "$out/blk.bin" 2>> "$out/zdbR-$label.err"
	./findace "$out/blk.bin" "$label $spec"
	wc -c < "$out/blk.bin" | sed "s/^/$spec bytes /"
done
zdb -dddd "$ds" > "$out/zdb-dddd-$label.txt" 2>&1
