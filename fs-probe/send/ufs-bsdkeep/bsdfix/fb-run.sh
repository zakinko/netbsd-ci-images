# FreeBSD: img/$1.img with each fsck of $F, the programs are f.*.  $1.sha are the
# files that are in it, if there is one.
b=$1
for f in $F; do
	cp img/$b.img t.img; md=$(mdconfig -a -t vnode -f t.img)
	./f.$f -d -fy /dev/$md > o1 2>&1; a=$?; mdconfig -d -u $md; cp t.img out/$f.img; gzip -1 < o1 > out/$f.txt.gz
	md=$(mdconfig -a -t vnode -f t.img)
	./f.$f -fn /dev/$md > o2 2>&1; c=$?; mkdir -p m; mount -r /dev/$md m
	x=$(sha256 -q m/.snap/s1 m/.snap/s2 m/.snap/s3 | sha256 -q | cut -c1-8)
	(cd m; find . -type f ! -path './.snap/*' -exec sha256 -r {} + | sort) > n.sha; umount m
	if [ -e $b.sha ]; then l="$(comm -23 $b.sha n.sha | wc -l | tr -d ' ') of $(wc -l < $b.sha | tr -d ' ') files changed"; else l=; fi
	echo "R $b $f: -fy exit $a, INCORRECT $(grep -c INCORRECT o1), copies $(grep -c 'Copyonwrite: snapino' o1); then -fn exit $c, INCORRECT $(grep -c INCORRECT o2), other $(grep -E 'DUP|BAD|UNREF|MISSING|WRONG|HASH' o2 | sort -u | tr '\n' ';' | cut -c1-120); snapshots $x; $l"
	grep -E 'Sanitizer|runtime error' o1 o2 | head -3 | sed 's/^/R   /'
	mdconfig -d -u $md
done
