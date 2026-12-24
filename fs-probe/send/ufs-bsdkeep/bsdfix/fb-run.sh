# FreeBSD: img/$1.img with each fsck of $F, the programs are f.*
b=$1
for f in $F; do
	cp img/$b.img t.img; md=$(mdconfig -a -t vnode -f t.img)
	./f.$f -fy /dev/$md > o1 2>&1; a=$?; mdconfig -d -u $md; cp t.img out/$f.img
	md=$(mdconfig -a -t vnode -f t.img)
	./f.$f -fn /dev/$md > o2 2>&1; c=$?
	x=$(mkdir -p m; mount -r /dev/$md m && sha256 -q m/.snap/s1 m/.snap/s2 m/.snap/s3 | sha256 -q | cut -c1-8; umount m)
	echo "R $b $f: -fy exit $a, INCORRECT $(grep -c INCORRECT o1); then -fn exit $c, INCORRECT $(grep -c INCORRECT o2), other $(grep -E 'DUP|BAD|UNREF|MISSING|WRONG|HASH' o2 | sort -u | tr '\n' ';' | cut -c1-120); snapshots $x"
	grep -E 'Sanitizer|runtime error' o1 o2 | head -3 | sed 's/^/R   /'
	mdconfig -d -u $md
done
