# snapcut.cmd: 8 MB of a file are written in place after a snapshot, then the power fails. Does the snapshot still have the old data after the
# boot, and after its file system has been filled? SY: how dd writes
nf -O${U:-2} -s 256m; mt -o ${L:-log}; yes old | head -c 8388608 > /mnt/f; sync; fc fss0 /mnt/s0; sync; sleep ${Z:-35}; ins /mnt/s0 f
yes new | head -c 8388608 > n; dd if=n of=/mnt/f bs=${B:-64k} conv=notrunc${SY:+,$SY} 2> /dev/null; say "dd exit $?"; sleep ${A:-2}; echo KILLME; sleep 60
#BOOT
[ ${L:-log} = log ] || fs -p; mt -o ${L:-log}; ins /mnt/s0 f; say "f: $(cksum < /mnt/f)"; yes xxx | dd bs=64k of=/mnt/g 2> /dev/null; sync; ins /mnt/s0 f; rm /mnt/g; um; fs -n -f
