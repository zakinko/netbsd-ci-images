# NetBSD: use t.img, whose first (or last) snapshot is damaged; the file sha
# has what the good snapshots show.
vnconfig -c vnd0 t.img; mkdir -p m
fsck_ffs -fn /dev/rvnd0d > o 2>&1; echo "R   fsck -fn before: $?"
mount /dev/vnd0d m; echo "R   mount $?"
dmesg | grep 'ffs_snapshot' | sort | uniq -c | sed 's/^/R   /'
echo x > m/new; sync; mkdir m/newd; rm m/new
n=0; while [ $n -lt 120 ]; do dd if=/dev/urandom of=m/newd/$n bs=3000 count=$((n % 40 + 1)) 2>/dev/null; n=$((n + 1)); done; sync
rm -rf m/c1 m/c2; dd if=/dev/urandom of=m/big bs=16384 seek=20 count=60 conv=notrunc 2>/dev/null; sync; echo "R   written"
view() { fssconfig -c fss1 m m/.snap/$1 2>&1 && echo "$1 $(dd if=/dev/rfss1 bs=64k 2>/dev/null | cksum -a sha256 -n | cut -d' ' -f1)"; fssconfig -u fss1 2>/dev/null; }
for s in s1 s2 s3; do
	a=$(view $s); if grep -q "^$a\$" sha 2>/dev/null; then echo "R   $s shows what it showed"; else echo "R   $s differs: $a"; fi
done
fssconfig -c fss0 m m/.snap/s4 && fssconfig -u fss0; echo "R   a new snapshot $?"; a=$(view s4); rm -rf m/newd; b=$(view s4)
[ -n "$a" ] && [ "$a" = "$b" ] && echo "R   the new snapshot stays the same" || echo "R   s4 $a / $b"
rm -f m/.snap/s1; echo "R   rm s1 $?"; echo y > m/last; sync
umount m; echo "R   umount $?"; fsck_ffs -fn /dev/rvnd0d > o 2>&1; echo "R   fsck -fn after: $?"; grep -E 'BAD|DUP|UNREF|MISS|INCO|WRONG|LINK' o | head -5 | sed 's/^/R     /'
mount /dev/vnd0d m && ls m/.snap | tr '\n' ' ' | sed 's/^/R   again: /'; echo; umount m; vnconfig -u vnd0; echo "R   end"
