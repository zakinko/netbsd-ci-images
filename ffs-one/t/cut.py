"""cut.py: the power fails N times (SEED: which ones) while files that a snapshot has are overwritten and removed, and files, directories and another
snapshot come and go (W: all, snap or new, what comes more often). After each: is the file system good after the replay, does the snapshot have the old data, and can all of it be removed?
The disk as it was at the first cut that ended badly is kept in res/z.img.xz."""
import os
import random
R = random.Random(int(os.environ.get('SEED', '1')))
L = os.environ.get('L', 'log')
OLD = 'old() { yes "old $1" | head -c $(($1 * $1 * 3000 + 700)); }; '
DO = OLD + r'''nf -O%d -s 128m; mt -o ''' + L + r'''; mkdir /mnt/k; for i in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do old $i > /mnt/k/$i; done; sync; fc fss0 /mnt/s0; sync; (sleep %.2f; echo KILLME) &
awk -v s=%d -v w=''' + os.environ.get('W', 'all') + r''' 'BEGIN {srand(s); for (z = 0; z < 4000; z++) {o = int(rand() * 9); if (w == "snap" && o >= 3 && o <= 6) o = 8; if (w == "new" && (o < 3 || o == 7)) o = 4; f = int(rand() * 16); n = 1 + int(rand() * 12); p = int(rand() * f * f * 3000 / 8192);
if (o < 3) print "dd if=/dev/zero of=/mnt/k/" f " bs=8k seek=" p " count=" n " conv=notrunc" (o ? "" : " oflag=sync"); else if (o == 3) print "rm -f /mnt/k/" f; else if (o == 4) print "dd if=/dev/zero of=/mnt/n" f " bs=" (n * 700) " count=" n;
else if (o == 5) print "mkdir /mnt/d" f "; echo x > /mnt/d" f "/a"; else if (o == 6) print "rm -rf /mnt/d" f " /mnt/n" p %% 16; else if (o == 7) print "sync"; else print "[ $((++z %% 6)) != 0 ] || { rm -f /mnt/s1; fssconfig -c fss1 /mnt /mnt/s1; fssconfig -u fss1; }"}}' > ops
while read l; do eval "$l"; done < ops > /dev/null 2>&1; sleep 30'''
CK = OLD + r'''mt -o ''' + L + r'''; um; fs -n -f && say "after the replay: clean" || say "after the replay: DAMAGE"
fsck_ffs -n -f $RD 2>&1 | grep -q "I=" && { mount -r $D /mnt; ls -lis /mnt | sed 's/^/R inode /'; umount /mnt; }
mt -o ''' + L + r'''; fssconfig fss3 /mnt /mnt/s0; mount -t ffs -r /dev/fss3 /snap; b=; for i in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do old $i | cmp -s - /snap/k/$i || b="$b $i"; done; umount /snap; fssconfig -u fss3; say "wrong files in the snapshot:${b:- none}"
rm -rf /mnt/[ksdn]*; um; fs -n -f && say "after rm: clean" || say "after rm: DAMAGE"'''
for i in range(int(os.environ.get('N', '40'))):
    print('#BOOT cut %d\n' % i + DO % (1 + i % 2, .5 + R.random() * R.choice((3, 12)), R.randrange(10 ** 6)))
    print('#HOST cp --sparse=always d.img p.img\n#BOOT\n' + CK)
    print('#HOST [ -e res/z.img.xz ] || ! tail -c 40000 l | grep -aq "replay: DAMAGE" || xz -T0 -c p.img > res/z.img.xz')
