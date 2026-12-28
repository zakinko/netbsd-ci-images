# expunge.cmd: a second snapshot while a removed file with an indirect block is open
for o in nolog log; do for u in 1 2; do say "==== UFS$u $o"; nf -O$u -s 256m; mt -o $o; dd if=/dev/urandom of=/mnt/big bs=64k count=16 2> /dev/null; ln /mnt/big /mnt/name2; put a 20; sync; cp /mnt/big old
fc fss0 /mnt/s1; exec 4< /mnt/big; rm /mnt/big; say "one name is left"; fc fss0 /mnt/s2; for b in 3 20 70 100; do dd if=/dev/zero of=/mnt/name2 bs=8k count=1 seek=$b conv=notrunc 2> /dev/null; done; sync; rm /mnt/name2; say "no name is left"
fc fss0 /mnt/s3; exec 4<&-; sync; um; mt -o $o; for s in s1 s2 s3; do fssconfig fss3 /mnt /mnt/$s; mount -t ffs -r /dev/fss3 /snap; for f in big name2; do [ ! -e /snap/$f ] && say "$s: no $f" || { cmp -s old /snap/$f && say "$s: $f unchanged" || say "$s: $f differs"; }; done; umount /snap; fssconfig -u fss3; done
rm -f /mnt/s1 /mnt/s2 /mnt/s3; um; fs -n -f; done; done
