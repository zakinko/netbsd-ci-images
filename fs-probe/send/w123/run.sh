#!/bin/bash
# fs/ufs and fs/ntfs3 at W=123 C=2: warnings of each series against the bare tree,
# alone and with all the series of that filesystem on top of each other.
set -u
P=$(cd "$(dirname "$0")" && pwd); cd "$1"; bad=0
build() { # fs out
	rm -f fs/$1/*.o
	make -j"$(nproc)" W=123 C=2 CHECK="$HOME/bin/sparse" fs/$1/ > "$2.log" 2>&1 || { echo "$2: BUILD FAILED"; grep -m5 'error:' "$2.log"; return 1; }
	grep -E "^(\./)?(fs/$1/|\.\./fs/$1/).*(warning|error):" "$2.log" | sed -E 's/:[0-9]+(:[0-9]+)?:/:/' | sort > "$2.w"
	echo "$2: CHECK lines $(grep -c '^  CHECK' "$2.log"), warnings $(wc -l < "$2.w")"
}
ap() { for p in "$1"/*.patch; do
	patch -p1 -F0 -f -i "$p" > o 2>&1 || { echo "DOES NOT APPLY $p"; cat o; return 1; }
	echo "applied $(basename "$p"), offsets $(grep -c offset o)"
	perl scripts/checkpatch.pl --strict --no-tree --ignore UNKNOWN_COMMIT_ID "$p" | grep '^total:'
	done; }
for fs in ufs ntfs3; do
	git checkout -q -- . ; build $fs base-$fs || exit 1
	for s in "$P"/$fs/*/; do n=$(basename "$s")
		git checkout -q -- .
		# more and third are written on top of the sets before them
		case $n in 2-more) ap "$P/ufs/1-cssize" >/dev/null;; 3-third) ap "$P/ufs/1-cssize" >/dev/null; ap "$P/ufs/2-more" >/dev/null;; esac
		echo "== $fs $n"; ap "$s" && build $fs $fs-$n || { bad=1; continue; }
		diff base-$fs.w $fs-$n.w | grep '^[<>]' | tee d; grep -q '^>' d && bad=1
	done
	git checkout -q -- . ; echo "== $fs all together"
	for s in "$P"/$fs/*/; do ap "$s" || { bad=1; echo "CONFLICT at $s"; }; done | grep -vE '^total'
	build $fs $fs-all && diff base-$fs.w $fs-all.w | grep '^>' && bad=1
done
echo "bad=$bad"; exit $bad
