# NetBSD: quota2 images and images with snapshots.
set -e
rnd() { dd if=/dev/urandom bs=$1 count=1 2>/dev/null; }
mk() {	# img newfs-args
	i=$1; shift; dd if=/dev/zero of=$i bs=1m count=0 seek=96 2>/dev/null
	newfs -F -s 96m $NEWFS "$@" $i > nf.txt || { cat nf.txt; exit 1; }
	vnconfig -c vnd0 $i; mkdir -p m; mount /dev/vnd0d m
	mkdir -p m/d/e/f m/.snap; rnd 1000 > m/f1; rnd 9000 > m/f2; rnd 5000000 > m/f3; rnd 3000 > m/d/e/g
	for n in 1 2 3 4 5 6; do mkdir -p m/old$n/x/y; done
	for n in 1 2 3; do echo $n > m/meta$n; done
	chown 1000:1000 m/f3 m/meta1
}
um() { umount m; fsck_ffs -fn /dev/rvnd0d > o 2>&1 || true; echo "$i"; tail -3 o; vnconfig -u vnd0; }
mk nq2.img -O 2 -q user -q group; um
mk nq1.img -O 1 -q user -q group; um
mk n0.img -O 0; um	# inodes of before 4.4BSD
tree() { n=0; while [ $n -lt $2 ]; do mkdir -p m/$1$((n % 8)); rnd $(( (n * n * 137) % 150000 + 1 )) > m/$1$((n % 8))/$n; n=$((n + 1)); done; }
snap() { fssconfig -c fss0 m m/.snap/$1; fssconfig -u fss0; }
mks() {
	mk "$@"; tree a 150; rnd 9000000 > m/big; sync; snap s1
	for n in 0 1 2; do rm -rf m/a$n; done; tree b 60
	dd if=/dev/urandom of=m/big bs=16384 seek=100 count=40 conv=notrunc 2>/dev/null
	snap s2; tree c 40; rm -rf m/b1 m/a3; echo tail >> m/f2; snap s3; tree e 10
	ls -lsio m/.snap
	for s in s1 s2 s3; do
		# such a file cannot be opened, only attached
		fssconfig -c fss1 m m/.snap/$s
		echo "$s $(dd if=/dev/rfss1 bs=64k 2>/dev/null | cksum -a sha256 -n | cut -d' ' -f1)"
		mkdir -p s; mount -r /dev/fss1 s
		(cd s; find . -type f ! -path './.snap/*' -exec cksum -a sha256 -n {} + | sort) > ${i%.img}.$s.sha
		umount s; fssconfig -u fss1
	done > ${i%.img}.snapsha
	cat ${i%.img}.snapsha; um
}
mks ns2.img -O 2
mks ns2s.img -O 2 -b 4096 -f 512
mks ns1.img -O 1
