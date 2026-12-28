# discard.cmd: a snapshot has used up the space; new links in one directory, rm in another one. U: 1 2, L: log nolog, N: rounds
r=0; while [ $r -lt ${N:-1} ]; do r=$((r + 1)); for u in ${U:-1 2}; do for l in ${L:-log nolog}; do say "==== UFS$u $l, round $r"; nf -O$u -s 64m; mt -o $l; mkdir /mnt/a /mnt/b /mnt/c
i=0; while [ $i -lt 400 ]; do echo x > /mnt/a/$i; i=$((i + 1)); done; sync; sync; fc fss0 /mnt/s0; : > /mnt/b/first; rm /mnt/a/0; sync; sync; sleep 1
dd if=/dev/zero of=/mnt/fill bs=8k 2> /dev/null; dd if=/dev/zero of=/mnt/fill2 bs=512 2> /dev/null; sync; sync; sleep 1
i=0; while [ $i -lt 20 ]; do ln /mnt/b/first /mnt/b/l$i; i=$((i + 1)); done; say "names in b: $(ls /mnt/b | wc -l)"; rm /mnt/a/399; say "rm exit $?"; say "names in b: $(ls /mnt/b | wc -l)"
um; fs -n -f; done; done; done
