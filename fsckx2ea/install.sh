#!/bin/sh
# Runs inside the guest as root: install.sh <ctl|fix>
# ctl is the snapshot's own kernel (kept by upgrade.sh as /root/sets/netbsd).
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
case $1 in
ctl) cp /root/sets/netbsd /netbsd ;;
fix) cp /root/p/w0/fix/netbsd /netbsd ;;
esac || exit 1
cksum -a sha256 /netbsd
