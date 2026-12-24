# NetBSD: use t.img, which has a damaged snapshot.  s1.sha .. s3.sha are the
# files that the good snapshots show.
vnconfig -c vnd0 t.img; mkdir -p m s
ck() { fsck_ffs $1 /dev/rvnd0d > o 2>&1; echo "R   fsck $1 $2: $?"; [ $1 = -fy ] || grep -vE '^\*\*|^$|clean|files, ' o | head -5 | sed 's/^/R     /'; }
ck -fn before; ck -fy before; ck -fn again
files() {	# snapshot: the files in it
	fssconfig -c fss1 m m/.snap/$1 && mount -r /dev/fss1 s && (cd s; find . -type f ! -path './.snap/*' -exec cksum -a sha256 -n {} + | sort)
	umount s; fssconfig -u fss1
}
same() { files $1 > n.sha 2> n.err; cmp -s $1.sha n.sha && echo "R   $1 shows the $(wc -l < $1.sha) files it had" || echo "R   $1 shows $(wc -l < n.sha) files, $(comm -23 $1.sha n.sha | wc -l) of $(wc -l < $1.sha) lost: $(comm -23 $1.sha n.sha | sed 's/.* //' | head -3 | tr '\n' ' ') $(head -1 n.err)"; }
mount /dev/vnd0d m; echo "R   mount $?"
dmesg | grep 'ffs_snapshot' | sort | uniq -c | sed 's/^/R   /'
echo "R   -- before any write"; for s in s1 s2 s3; do same $s; done; echo "R   -- write"
echo x > m/new; sync; mkdir m/newd; rm m/new
n=0; while [ $n -lt 120 ]; do dd if=/dev/urandom of=m/newd/$n bs=3000 count=$((n % 40 + 1)) 2>/dev/null; n=$((n + 1)); done; sync
rm -rf m/c1 m/c2; dd if=/dev/urandom of=m/big bs=16384 seek=20 count=60 conv=notrunc 2>/dev/null; sync; echo "R   written"
for s in s1 s2 s3; do same $s; done
fssconfig -c fss0 m m/.snap/s4 && fssconfig -u fss0; echo "R   a new snapshot $?"; files s4 > s4.sha; rm -rf m/newd; sync; same s4
dd if=/dev/urandom of=m/big bs=16384 seek=200 count=60 conv=notrunc 2>/dev/null; sync; echo "R   -- big written again"; same s4; same s2
rm -f m/.snap/s1; echo "R   rm s1 $?"; echo y > m/last; sync; same s2; same s4
umount m; echo "R   umount $?"; ck -fn after
mount /dev/vnd0d m && ls m/.snap | tr '\n' ' ' | sed 's/^/R   again: /'; echo; umount m; vnconfig -u vnd0; echo "R   end"
