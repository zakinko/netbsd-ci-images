# repeat.sh <1|2> <s1|s2>: a snapshot that is shorter than its list of blocks
set -x
dd if=/dev/zero of=t.img bs=1m count=0 seek=96
newfs -F -s 96m -O $1 t.img > /dev/null
vnconfig vnd0 t.img; mount /dev/vnd0d /mnt; mkdir /mnt/.snap
cp -R /usr/share/misc /mnt/a; cp -R /usr/share/misc /mnt/b
for s in s1 s2; do fssconfig -c fss0 /mnt /mnt/.snap/$s; fssconfig -u fss0; rm -r /mnt/a/*[a-m]; done
umount /mnt; fsck_ffs -fn /dev/rvnd0d | tail -1
printf "cd .snap\ncd $2\nchlen 100\nquit\n" | fsdb -f /dev/rvnd0d | tail -3
mount /dev/vnd0d /mnt; echo "mount $?"
rm -r /mnt/b; sync; cp -R /usr/share/misc /mnt/c; sync; echo written
umount /mnt; echo "R   umount $?"; vnconfig -u vnd0; echo "R   end"
