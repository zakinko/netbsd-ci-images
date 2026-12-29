#!/bin/sh
# prep.sh <arch>: dest, root.raw (ffs)
A=$1; case $A in i386) X=tgz Z=-z ;; amd64) X=tar.xz Z=-J ;; *) X=tgz Z=-z ;; esac
U=https://nycdn.netbsd.org/pub/NetBSD-daily/HEAD; mkdir -p out $HOME/dest log
curl --retry 8 --retry-all-errors -fsSL $U/ | grep -oE '20[0-9]{12}Z' | sort -ur | while read s; do curl -fsI $U/$s/$A/binary/sets/etc.$X > /dev/null && echo $s && break; done | head -1 | tee out/snap
get() { curl --retry 8 --retry-all-errors --retry-delay 30 -sSfL $U/$(cat out/snap)/$A/binary/sets/$1.$X; }
for s in base comp; do get $s | tar $Z -xf - -C $HOME/dest || exit 1; done
mkdir root; for s in base etc; do get $s | sudo tar $Z -xpf - -C root || exit 1; done
sudo mkdir -p root/t; $(ls $HOME/tools/bin/*--netbsd*-gcc) --sysroot=$HOME/dest -O2 -Wall -Wextra -static -o lt ld-virtio/lt.c && sudo cp lt root/t/ || exit 1
sudo cp ld-virtio/rc root/etc/rc; case $A in virt68k) e=be ;; *) e=le ;; esac
sudo $HOME/tools/bin/nbmakefs -s 1200m -t ffs -B $e -o version=1,bsize=16384,fsize=2048 root.raw root > /dev/null || exit 1; sudo chmod 666 root.raw; sudo rm -rf root
