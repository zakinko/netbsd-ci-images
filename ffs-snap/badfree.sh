#!/bin/sh
# ubuntu で走る: badfree.sh <kernel の名前>: badsnap.sh を、よその OS が切った snapshot の block を fsck_ffs が空きに戻した後の fs だけで走らせる。
sed -e "/^cat > cases/,/^EOT/c\\
printf 's1 trunc - -\\\\ns2 trunc - -\\\\n' > cases" -e 's/^mt \$L; dmesg/fs -y -f; mt $L; dmesg/' ffs-snap/badsnap.sh > bf.sh
grep -c 'fs -y -f' bf.sh; grep cases bf.sh; exec sh bf.sh $1
