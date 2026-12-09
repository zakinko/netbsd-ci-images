#!/bin/sh
# Runs inside the guest as root: install.sh <ctl|fix>
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
cd /root/p/w0/$1 || exit 1
cp netbsd /netbsd || exit 1
L=$(ls /usr/lib/librumpfs_ffs.so.*.* | head -1)
cp librumpfs_ffs.so $L || exit 1
cksum -a sha256 /netbsd $L
