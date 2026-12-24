#!/bin/sh
# be.sh NAME MB KIND NEWFSARGS...  runvm.sh で立てた big endian の guest の中で走らせる。
# image は root の file system の file で、vnd に載せる。
N=$1; MB=$2; K=$3; shift 3
export PATH=/sbin:/usr/sbin:/bin:/usr/bin
cd /root/lfs-img || exit 1
P=$(sysctl -n kern.rawpartition | awk '{ printf "%c", 97 + $1 }')
[ $MB = 0 ] || dd if=/dev/zero of=/root/$N.img bs=1048576 count=$MB 2>/dev/null
vnconfig vnd0 /root/$N.img
sh job.sh make /dev/vnd0$P /dev/rvnd0$P $K /root/$N.make "$@"
sh job.sh ref /dev/vnd0$P /dev/rvnd0$P $K /root/$N.ref
vnconfig -u vnd0
sync
