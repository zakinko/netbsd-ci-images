# a snapshot is removed and its blocks go to a file that is written with O_SYNC. Does the file have its data after the power fails and the log is replayed?
#BOOT
nf -O2 -s 24m; mt -o log; mkdir /mnt/d; j=0; while [ $j -lt 200 ]; do echo $j > /mnt/d/$j; j=$((j + 1)); done; sync; sync
fc fss1 /mnt/s1; rm -f /mnt/s1; sync; yes "the new file" | head -c 19660800 > /var/shm/src; dd if=/var/shm/src of=/mnt/f bs=64k oflag=sync 2>&1 | tail -1; say "written: $(ls -l /mnt/f | awk '{print $5}') $(cksum < /mnt/f)"; echo KILLME; sleep 30
#BOOT
mt -o log; n=$(ls -l /mnt/f | awk '{print $5}'); say "read:    $n $(cksum < /mnt/f)"; say "expected: $(yes "the new file" | head -c $n | cksum)"; um; fs -n -f && say clean
