#!/bin/bash
# Volumes made to hurt: craft.sh ENVDIR SHARE OUT FUZZFROM FUZZTO
e=$1 s=$2 o=$3 h=$(dirname $0); mkdir -p $o
# An oops ends the guest, rather than leave it to the timeout.
export H2_APPEND='oops=panic panic=1'
{ echo ". /host/vars"; cat $h/job-craft.sh; } > $s/job.sh
echo seed > $s/case; $h/qemu.sh $e $s 900 || { cat $s/job.log; exit 1; }
cases="clone flush2 none namlen-nodata namlen-long inode-short pfs-namelen dataoff-range dataoff-header radix-63 radix-33 keybits keybits-ind loop size-neg size-huge symlink-size direct-size type-ino type-bref comp check inum-dup dir-self freemap-linear freemap-free"
for c in $cases; do
	echo $c > $s/case; : > $s/console.log; : > $s/job.log
	r=$($h/qemu.sh $e $s 900); echo "=== $c"; cat $s/job.log; echo "$r" | head -12; cp $s/console.log $o/console.$c
done
echo fuzz > $s/case; echo $5 > $s/to; i=$4; boots=0
while [ $i -le $5 ]; do
	echo $i > $s/from; echo $i > $s/at; : > $s/console.log
	$h/qemu.sh $e $s $((600 + ($5 - i) * 60)) > $o/q; r=$?; boots=$((boots + 1)); a=$(cat $s/at)
	[ $r = 0 ] && break
	echo "=== fuzz $a stopped the guest ($r)"; head -4 $s/fuzz.$a; sed -n 2,7p $o/q; grep -aE 'RIP: 0010|Workqueue|^\[.*\] +hammer2_' $s/console.log | head -4 | cut -c1-140
	sed -n "/== FUZZ $a\$/,\$p" $s/console.log | head -200 > $o/fuzz-console.$a; cp $s/fuzz.$a $o/
	i=$((a + 1)); [ $boots -lt 60 ] || { echo "60 boots, stopping at $i"; break; }
done
echo "fuzz: seeds $4 to $a, $boots boots"
exit 0
