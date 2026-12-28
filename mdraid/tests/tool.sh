#!/bin/sh
# mdinspect --read against what the kernel put into every array, and a few
# things it has to say.
#
# usage: tool.sh mdinspect pattern vector-directory image-directory

tool=$1 pattern=$2 vec=$3 img=$4
fail=0 n=0

check()
{
	n=$((n + 1))
	if [ "$1" -ne 0 ]; then
		echo "tool.sh: $2"
		fail=$((fail + 1))
	fi
}

for dir in "$vec"/images/*; do
	a=${dir##*/}
	size=$(sed -n 's/.*"sectors": "\([0-9]*\)".*/\1/p' "$dir/array.json")
	set -- "$img/$a".m*
	if [ "$a" = r10-f3-7-set1 ]; then
		$tool --read "$@" >/dev/null 2>&1
		[ $? -eq 1 ]
		check $? "$a: not refused"
		continue
	fi
	$tool --read "$@" >"$img/out"
	check $? "$a: cannot read"
	$pattern 0 "$size" | cmp - "$img/out"
	check $? "$a: wrong contents"
	$tool "$@" >"$img/out"
	check $? "$a: status"
	grep "size.* $size sectors" "$img/out" >/dev/null
	check $? "$a: wrong size"
done

# A part, across chunks and at the end.
$tool --read -o 1000 -n 500 "$img"/r5-ls.m* >"$img/out"
check $? "part"
$pattern 1000 500 | cmp - "$img/out"
check $? "part"
$tool --read -o 18431 -n 500 "$img"/r5-ls.m* >"$img/out"
check $? "end"
$pattern 18431 1 | cmp - "$img/out"
check $? "end"

# Without a member.
$tool --read "$img/r1-1.2.m1" >"$img/out"
check $? "half a mirror"
$pattern 0 14336 | cmp - "$img/out"
check $? "half a mirror"
$tool "$img/r5-ls.m0" "$img/r5-ls.m1" "$img/r5-ls.m3" >"$img/out"
check $? "degraded"
grep 'missing.*1 of 4' "$img/out" >/dev/null
check $? "degraded"

# RAID4 and RAID5 without any one, RAID6 without any two.
for dir in "$vec"/images/r[456]*; do
	a=${dir##*/}
	size=$(sed -n 's/.*"sectors": "\([0-9]*\)".*/\1/p' "$dir/array.json")
	$pattern 0 "$size" >"$img/want"
	set -- "$img/$a".m*
	for x in "$@"; do
		for y in "$@"; do
			case $a in
			r6*)	[ "$x" \< "$y" ] || continue;;
			*)	[ "$x" = "$y" ] || continue;;
			esac
			rest=
			for f in "$@"; do
				[ "$f" = "$x" ] || [ "$f" = "$y" ] ||
				    rest="$rest $f"
			done
			# shellcheck disable=SC2086
			$tool --read $rest >"$img/out"
			check $? "$a without ${x##*.} ${y##*.}"
			cmp "$img/want" "$img/out"
			check $? "$a without ${x##*.} ${y##*.}: contents"
		done
	done
done
$tool --read "$img/r5-ls.m0" "$img/r5-ls.m1" >"$img/out" 2>/dev/null
[ $? -eq 1 ] && [ ! -s "$img/out" ]
check $? "two of four are read"
$tool --read "$img/r5-ls.m0" "$img/r5-la.m1" >/dev/null 2>&1
[ $? -eq 1 ]
check $? "mixed"
$tool --read "$img/r0-alt.m0" "$img/r0-alt.m1" >/dev/null 2>&1
[ $? -eq 1 ]
check $? "incomplete"

# The arrays of more/, among them big-endian ones: every block says where it is.
# Of the l- ones, most was never written.
for dir in "$vec"/more/*; do
	a=${dir##*/}
	mkdir -p "$img/more"
	rm -f "$img/more"/*
	for f in "$dir"/*.xz; do
		m=${f##*/}
		xz -dc "$f" >"$img/more/${m%.img.xz}"
	done
	case $a in
	j-*|k3*-r0-c12|lay-n2o2-5|lay-n3o2-7)
		$tool --read "$img/more"/m* >/dev/null 2>&1
		[ $? -eq 1 ]
		check $? "$a: not refused"
		continue;;
	*-r5-*|*-r6-*)
		without="none m0 m1 m2";;
	*)
		without=none;;
	esac
	case $a in
	l-*|*dirty)	without=none;;	# 7.1, 7.2
	esac
	for x in $without; do
		rm -f "$img/more/$x"
		$tool --read "$img/more"/m* >"$img/out"
		check $? "$a without $x: cannot read"
		case $a in
		l-*)	;;
		*)	LC_ALL=C awk '
			    { s = int((NR - 1) / 128) * 8 }
			    substr($0, 1, 1) != "S" || length($0) != 31 ||
			    substr($0, 2, 15) + 0 != s { exit bad = 1 }
			    END { exit bad || NR == 0 }' "$img/out"
			check $? "$a without $x: wrong contents";;
		esac
		[ "$x" = none ] || xz -dc "$dir/$x.img.xz" >"$img/more/$x"
	done
done
rm -rf "$img/more"

rm -f "$img/out" "$img/want"
echo "tool.sh: $n checks, $fail failures"
[ "$fail" -eq 0 ]
