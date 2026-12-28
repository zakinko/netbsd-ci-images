#!/bin/sh
# Gives the target members that somebody has tampered with, uses what comes of
# it.  mdassemble would keep most of them from the kernel, so the table is made
# here.
#
#	hostile.sh program first last
#
# program is tests/hostile.c; first and last are seeds.  Needs root and a
# kernel that is worth crashing, best with DIAGNOSTIC, LOCKDEBUG and KASAN.  It
# uses vnd0 to vnd3 and touches nothing else.

PATH=/sbin:/usr/sbin:/bin:/usr/bin
prog=$1 seed=$2 last=$3
w=$(mktemp -d /var/tmp/hostile.XXXXXX) || exit 1
devs="/dev/vnd0d /dev/vnd1d /dev/vnd2d /dev/vnd3d"
dev=/dev/mapper/rhostile

stop()
{
	try=0
	while dmsetup info hostile >/dev/null 2>&1; do
		dmsetup remove hostile >/dev/null 2>&1
		try=$((try + 1))
		[ $try -lt 100 ] || { echo "cannot stop"; exit 1; }
		sleep 0.1
	done
}

running()
{
	dmsetup status hostile 2>/dev/null | grep ' mdraid ' >/dev/null
}

# start uuid mode: a member that the target refuses is left out, and it says
# itself how long the array is
start()
{
	size=8 use=$devs
	for try in 1 2 3 4 5 6; do
		dmesg | tail -1 >$w/before
		echo "0 $size mdraid $1 $2 $use" |
		    dmsetup create hostile >/dev/null 2>&1
		running && return 0
		stop
		dmesg | awk 'NR == FNR { b = $0; next } p; $0 == b { p = 1 }' \
		    $w/before - >$w/why
		not=$(sed -n 's/.*mdraid [^ ]*: \([^ ]*\): error .*/\1/p' $w/why)
		size=$(sed -n 's/.*the array has \([0-9]*\) sectors.*/\1/p' \
		    $w/why)
		if [ -n "$not" ]; then
			rest= size=8
			for d in $use; do
				[ $d = $not ] || rest="$rest $d"
			done
			use=$rest
			[ -n "$use" ] || return 1
		elif [ -z "$size" ]; then
			return 1
		fi
	done
	return 1
}

trap 'stop; for i in 0 1 2 3; do vndconfig -u vnd$i 2>/dev/null; done; rm -rf $w' EXIT
started=0 written=0
while [ $seed -le $last ]; do
	what=$($prog $w $seed) || exit 1
	for i in 0 1 2 3; do
		vndconfig vnd$i $w/m$i || exit 1
	done
	case $((seed % 4)) in
	0)	mode=ro;;
	1)	mode=rw;;
	*)	mode=rw-degraded;;
	esac
	mdassemble $devs >/dev/null 2>&1
	res="not started"
	if start 00112233445566778899aabbccddeeff $mode ||
	    start 3322110077665544bbaa9988ffeeddcc $mode; then
		started=$((started + 1)) res=read-only
		len=$(dmsetup table hostile | awk '{print $2; exit}')
		dd if=$dev of=/dev/null bs=32k count=$((len / 64)) 2>/dev/null
		if [ $len -ge 24 ] && dd if=/dev/urandom of=$dev bs=4k count=3 2>/dev/null; then
			written=$((written + 1)) res=written
			dd if=/dev/urandom of=$dev bs=20k \
			    count=$((len / 40)) 2>/dev/null &
			dd if=$dev of=/dev/null bs=12k \
			    count=$((len / 24)) 2>/dev/null &
			wait
		fi
	fi
	stop
	for i in 0 1 2 3; do
		vndconfig -u vnd$i 2>/dev/null
	done
	echo "$seed $what: $res"
	seed=$((seed + 1))
done
echo "$started started, $written written"
