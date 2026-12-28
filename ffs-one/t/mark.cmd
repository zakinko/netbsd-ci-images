# mark.cmd: fsck_ffs -y clears a snapshot without a link
for x in "1 8192 1024" "2 16384 2048" "1 4096 512" "2 8192 8192"; do set -- $x; say "==== UFS$1 -b $2 -f $3"; nf -O$1 -b $2 -f $3 -s 48m; mt; fc fss0 /mnt/s1; fc fss0 /mnt/s2; i=$(ls -i /mnt/s2 | awk '{print $1}'); um
printf 'inode %s\nlinkcount 0\ninode 2\nrm s2\nquit\n' $i | fsdb -f $RD > $O 2>&1; say "fsdb $?"; fs -y -f; fs -n -f; mt; dd if=/dev/urandom of=/mnt/f bs=1k count=30 2> /dev/null; ins /mnt/s1 .; rm -f /mnt/s1; um; fs -n -f; done
