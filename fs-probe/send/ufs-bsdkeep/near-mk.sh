# FreeBSD: a long directory and a file, and then two snapshots
set -e
for a in "d2 16384 2048" "d2s 4096 512"; do
	set -- $a; truncate -s 160M $1.img; md=$(mdconfig -a -t vnode -f $1.img); newfs -O 2 -b $2 -f $3 /dev/$md > /dev/null
	mkdir -p m; mount /dev/$md m; mkdir -p m/.snap m/dd; head -c 9000000 /dev/random > m/big
	(cd m/dd; jot -w 'N-a-name-that-is-long-enough-to-fill-the-directory-%05d' 4000 | xargs touch)
	mkdir m/ff; (cd m/ff; head -c 900 /dev/random > ../r; for n in $(jot -w 'F%04d' 3000); do cat ../r; done | split -b 900 -a 3 - F)
	sync; mksnap_ffs m/.snap/s1 2> /dev/null || mksnap_ffs m m/.snap/s1
	echo x > m/after; mksnap_ffs m/.snap/s2 2> /dev/null || mksnap_ffs m m/.snap/s2
	ls -ld m/dd; ls -ls m/.snap; umount m; fsck_ffs -fn /dev/$md > o; echo "$1 fsck $? $(wc -l < o)"; mdconfig -d -u $md
done
