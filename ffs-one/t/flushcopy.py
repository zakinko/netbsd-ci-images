"""flushcopy.py: the power fails while the log is flushed after files were removed, and a snapshot gets copies of the fragments of some of them.
The file system is full, so there is only the space of the removed files for these copies. (IOPS makes the flush long enough.)"""
import os
for i, sl in enumerate(os.environ.get('SL', '1 2 3 4 5 6').split()):
    print(r'''#BOOT the power fails %s s after sync
nf -O%d -s 24m; mt -o log; mkdir /mnt/s /mnt/b; j=0; while [ $j -lt 300 ]; do yes "small $j" | head -c 5000 > /mnt/s/$j; j=$((j + 1)); done; sync; fc fss0 /mnt/s0
j=0; while [ $j -lt 100 ]; do yes "big $j" | head -c 8192 > /var/shm/src; dd if=/var/shm/src of=/mnt/b/$j bs=8k seek=12 count=1 2> /dev/null; j=$((j + 1)); done; dd if=/dev/zero of=/mnt/fill bs=8k 2> /dev/null; sync; sync; say "$(df -k /mnt | tail -1 | tr -s ' ')"
rm -rf /mnt/b; rm -rf /mnt/s; (sleep %s; echo KILLME) & sync; say "sync has ended"; sleep 30
#BOOT
mt -o log; um; fs -n -f && say "after the replay: clean" || { grep -q "I=\|MISSING" $O && say "after the replay: DAMAGE" || say "after the replay: only the free count in the superblock"; }''' % (sl, 1 + i % 2, sl))
