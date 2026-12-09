#!/bin/sh
# Fed to the guest's sh as root: put a file system on the second disk
# and mount it on /root/p, for good (fstab).  The root of some images
# is too small for the test images.
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
set -e
d=$(sysctl -n hw.disknames | tr ' ' '\n' | grep -E '^(ld|sd|wd)1$')
case $(sysctl -n kern.rawpartition) in
2) r=c ;;
3) r=d ;;
*) echo "raw partition?"; exit 1 ;;
esac
# -I: the label the kernel makes up for an unlabelled disk says unused.
newfs -I -O 2 /dev/r$d$r > /dev/null
mkdir -p /root/p
echo "/dev/$d$r /root/p ffs rw,log 0 0" >> /etc/fstab
mount /root/p
df -h /root/p
