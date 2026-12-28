# discarderr.cmd: the disk returns errors for the writes to the log while directories are made and removed
#HOST rm -f nbd.s nbd.fail; python3 -I ffs-one/nbdfail.py d.img nbd.s 50331648 536870912 nbd.fail 0 > nbd.o 2>&1 & sleep 2
#BOOT
nf -O${U:-2} -s 48m; mt -o log; mkdir /mnt/d; put p 50; sync; sync; sleep 1; echo FAILON; sleep 2; (i=0; while [ $i -lt 200 ]; do mkdir /mnt/d/$i; echo $i > /mnt/d/$i/f; [ $((i % 3)) != 0 ] || rm -r /mnt/d/$i; i=$((i + 1)); done) 2>&1 | tail -3; sync; sleep 2; sysctl -w kern.maxvnodes=1000 | tail -1; find /mnt > /dev/null
echo FAILOFF; sleep 2; say "in d: $(ls /mnt/d | wc -l)"; mkdir /mnt/after; say "mkdir after the errors exit $?"; sync; um; fs -y -f | tail -3; fs -n -f
#HOST grep -c FAILED nbd.o; head -5 nbd.o; rm -f nbd.s nbd.fail
