# snaprm.cmd: W processes remove directories and small files in all cylinder groups while N snapshots need the old blocks. The log has 1 MB
for r in 1 2 3; do say "==== round $r"; nf -O2 -b 16k -f 2k -s 1000m; mt -o log; i=0; while [ $i -lt 640 ]; do mkdir /mnt/d$i; echo $i > /mnt/d$i/f; i=$((i + 1)); done; sync
i=0; while [ $i -lt ${N:-8} ]; do fc fss0 /mnt/s$i; i=$((i + 1)); done; sync; sleep 1
k=0; while [ $k -lt ${W:-8} ]; do (i=$k; while [ $i -lt 640 ]; do rm /mnt/d$i/f; rmdir /mnt/d$i; i=$((i + ${W:-8})); done) & k=$((k + 1)); done; wait; sync; say "names left: $(ls /mnt | wc -l)"; um; fs -n -f; done
