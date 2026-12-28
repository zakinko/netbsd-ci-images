#!/bin/sh
# Every array of tests/vectors/images through dm: as it was made, and without
# each of its members.  Runs as root under NetBSD; the images are given to it
# by vnd.
#
# usage: images.sh vector-directory work-directory [array ...]
#
# mdassemble and pattern (tests/pattern.c) have to be in $PATH.

PATH=/sbin:/usr/sbin:/bin:/usr/bin
vec=$1 work=$2
shift 2
[ $# -gt 0 ] || set -- $(cd "$vec/images" && ls)
bad=0 n=0

say()
{
	n=$((n + 1))
	if [ "$1" = bad ]; then
		bad=$((bad + 1))
	fi
	echo "$@"
}

remove()
{
	try=0
	until dmsetup remove t >/dev/null 2>&1; do
		try=$((try + 1))
		[ $try -lt 20 ] || return 1
		sleep 0.2
	done
}

# The array t, not a sector more than it has.
read_all()
{
	len=$(dmsetup table t | awk '{print $2; exit}')
	dd if=/dev/mapper/rt bs=64k count=$((len / 128)) 2>/dev/null
	dd if=/dev/mapper/rt bs=512 skip=$((len / 128 * 128)) \
	    count=$((len % 128)) 2>/dev/null
}

# read_it name device ...: does the target give out what is expected?
read_it()
{
	what=$1
	shift
	if ! mdassemble -c t "$@" >"$work/out" 2>&1 ||
	    ! dmsetup status t 2>/dev/null | grep mdraid >/dev/null; then
		remove
		case $what in
		r10-f3-7-set1*)		# refused by Linux as well
			say ok "$what" refused;;
		*-without-*)
			say none "$what" "$(grep '^#' "$work/out" | tail -1)";;
		*)
			say bad "$what" "$(cat "$work/out")";;
		esac
		return
	fi
	if read_all | cmp - "$work/want"; then
		say ok "$what" "$(dmsetup status t)"
	else
		say bad "$what" "wrong data"
	fi
	remove || say bad "$what" "cannot be removed"
}

for a; do
	set --
	i=0
	for f in "$vec/images/$a"/m*.xz; do
		xz -dc "$f" >"$work/$i.img"
		[ -e /dev/vnd${i}d ] || (cd /dev && sh MAKEDEV vnd$i)
		vndconfig vnd$i "$work/$i.img" || exit 1
		set -- "$@" /dev/vnd${i}d
		i=$((i + 1))
	done
	size=$(sed -n 's/.*"sectors": "\([0-9]*\)".*/\1/p' \
	    "$vec/images/$a/array.json")
	pattern 0 "$size" >"$work/want"
	read_it "$a" "$@"
	for out; do
		rest=
		for d; do
			[ "$d" = "$out" ] || rest="$rest $d"
		done
		[ -z "$rest" ] || read_it "$a-without-${out#/dev/}" $rest
	done
	while [ $i -gt 0 ]; do
		i=$((i - 1))
		vndconfig -u vnd$i
	done
done
echo "$n tests, $bad bad"
[ $bad -eq 0 ]
