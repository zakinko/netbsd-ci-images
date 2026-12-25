#!/bin/sh
# ubuntu で走る: claim.sh <kernel の名前>: snapshot の在る fs で、大きい file の rm の途中で電源が切れた (cut) か、inode が消えた (clri) 後、
# fsck_ffs が空きに戻した block を snapshot の写しに使っても、止まらず、snapshot の中の file が元のままか。
V=$1; . ffs-snap/common.sh
for O in 1 2; do for how in cut.3 cut1 cut2 clri rm; do
	echo "#### $V UFS$O $how"; new 128m
	case $how in cut*) A="(rm /mnt/big &); sleep ${how#cut}; echo KILLME; sleep 30"; IOPS=400 ;; clri) A="n=\$(ls -i /mnt/big | awk '{ print \$1 }'); um; clri /dev/rld2d \$n; echo T clri exit \$?"; IOPS= ;; rm) A="rm /mnt/big; um"; IOPS= ;; esac
	boot 300 "$P newfs -I -O$O -s 128m /dev/rld2d > /dev/null; mt; dd if=/dev/urandom of=/mnt/old bs=64k count=640 2> /dev/null; dd if=/dev/urandom of=/mnt/big bs=64k count=640 2> /dev/null; sync; for f in old big; do md5 < /mnt/\$f | sed \"s/^/T before \$f: /\"; done
fc fss0 /mnt/s0; fc fss0 /mnt/s1; sync; sync; sleep 1; $A"
	IOPS=; boot 300 "$P fs -y; fs -n -f; mt || mt -f; ls -ls /mnt | sed 's/^/T /'; for s in s0 s1; do insnap /mnt/\$s /snap/old; insnap /mnt/\$s /snap/big; done; dd if=/dev/zero of=/mnt/old bs=64k count=300 conv=notrunc 2> /dev/null; echo T dd exit \$?; sync; echo T written \$(df -k /mnt | tail -1); for s in s0 s1; do insnap /mnt/\$s /snap/old; insnap /mnt/\$s /snap/big; done; rm -f /mnt/s0; echo T rm snapshot exit \$?; insnap /mnt/s1 /snap/big; rm -f /mnt/s1; echo T rm snapshot exit \$?; um; fs -n -f"
done; done
exit 0
