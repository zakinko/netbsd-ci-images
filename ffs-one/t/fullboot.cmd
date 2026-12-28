# fullboot.cmd: as full.cmd, with a power cut before the snapshot is removed
nf -O${U:-2} -s 64m; mt -o ${L:-nolog}; dd if=/dev/zero of=/mnt/old bs=64k count=600 2> /dev/null; dd if=/dev/zero of=/mnt/big bs=64k count=32 2> /dev/null; sync; fc fss0 /mnt/s0
for b in 0 1; do i=$b; while [ $i -lt 4800 ]; do dd if=/dev/zero of=/mnt/old bs=8k count=1 seek=$i conv=notrunc > /dev/null 2>&1 || break; i=$((i + 2)); [ $((i % 400)) -gt 1 ] || echo $i; done; say "stopped at $i"; sync; done; sync; sleep 35; df -k /mnt | tail -1; echo KILLME; sleep 60
#BOOT
[ ${L:-nolog} = log ] || fs -p; mt -o ${L:-nolog}; rm -f /mnt/s0 2>&1 | sed 's/^/R /'; [ ! -e /mnt/s0 ]; say "the snapshot is gone: $?"; sync; df -k /mnt | tail -1; rm /mnt/big; say "rm of the file exit $?"; um; fs -n -f
