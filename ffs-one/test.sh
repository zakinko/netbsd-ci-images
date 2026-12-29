#!/bin/sh
# test.sh <variant> <k|g|n> <test> [NAME=value...] (a comma is a space): run t/<test>.cmd, the log is res/<test>[-values]-<variant>.<k|g>.log.
# BIG=1 makes the file systems big-endian
v=$1 k=$2 t=$3; shift 3; [ -f in/netbsd.$k ] || exit 1; n=$t$(echo "$*" | sed 's/[^A-Za-z0-9]//g; s/^./-&/')-$v.$k; for x; do export "$x"; done
if [ ! -d root ]; then
	S=https://nycdn.netbsd.org/pub/NetBSD-daily/HEAD/$(cat in/snap)/amd64/binary/sets; mkdir root
	for s in base rescue etc $(case $t in (atf|mtime) echo tests;; esac); do curl --retry 8 --retry-all-errors --retry-delay 20 -sSfL $S/$s.tar.xz | sudo tar -xJpf - -C root || exit 1; done
	sudo mkdir root/v; sudo cp -R in/fsck_ffs in/bin root/v/; sudo cp in/fsck_ffs root/sbin/fsck_ffs; sudo cp ffs-one/rc root/etc/rc
	for l in fs_ffs fs_lfs fs_ext2fs vfs; do sudo cp in/librump$l.so $(find root/usr/lib -name "librump$l.so.*" -type f | head -1); done
	truncate -s 3g root.raw; sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F root.raw; sudo chmod 666 root.raw
fi
mkdir -p res; truncate -s 0 d.img; truncate -s ${SIZE:-512m} d.img; qemu-img create -q -f qcow2 -o cluster_size=4k e.img 64M
{ [ -z "$BIG" ] || echo "BE='-B be'"; for x; do echo "${x%%=*}='$(echo "${x#*=}" | tr , ' ')'"; done; } > vars
if [ -f ffs-one/t/$t.py ]; then python3 -I ffs-one/t/$t.py > c.cmd || exit 1; else cp ffs-one/t/$t.cmd c.cmd; fi
r=$(python3 -I ffs-one/run.py in/netbsd.$k c.cmd l)
{ echo "# $v: trunk $(cat in/rev), diffs: $(sed -n "s/^$v+*: *//p" ffs-one/variants)"; echo "# kernel $k, test $t $*: $r"; cat l; } > res/$n.log
echo "#### $n: $r"; grep -aE '^R |^   |panic|=== host|fatal|assert' res/$n.log | cut -c1-200 | tail -${TAIL:-150}
