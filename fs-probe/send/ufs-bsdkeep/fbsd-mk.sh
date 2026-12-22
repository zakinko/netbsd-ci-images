# FreeBSD: make the images.  Run where the *.img are to be.
set -e
att() { mdconfig -a -t vnode -f $1; }
rnd() { head -c $1 /dev/random; }
mk() {	# img newfs-args
	i=$1; shift; truncate -s 96M $i; md=$(att $i)
	newfs "$@" /dev/$md > /dev/null
	mkdir -p m; mount /dev/$md m; mkdir -p m/d/e/f m/.snap
	rnd 1000 > m/f1; rnd 9000 > m/f2; rnd 5000000 > m/f3; rnd 3000 > m/d/e/g
	for n in 1 2 3 4 5 6; do mkdir -p m/old$n/x/y; done
	for n in 1 2 3; do echo $n > m/meta$n; done
	touch -a -d 2026-01-02T03:04:05.123456789Z m/meta1 m/meta2 m/meta3
	touch -m -d 2026-02-03T04:05:06.987654321Z m/meta1 m/meta2 m/meta3
}
um() { umount m; fsck_ffs -fn /dev/$md > o 2>&1; echo "$i fsck $? lines $(wc -l < o)"; dumpfs /dev/$md | sed -n 1,4p; mdconfig -d -u $md; }
eas() {
	for n in s b w; do rnd 700 > m/ea$n; done
	setextattr user small value m/eas
	rnd 5000 | setextattr -i user big m/eab
	rnd $1 | setextattr -i user wide m/eaw
	ln -s f1 m/ealink; setextattr -h user small value m/ealink
	ln -s f1 m/ealink2; setextattr -h user small value m/ealink2
	mkfifo m/eafifo; setextattr user small value m/eafifo
	mkdir m/eadir; setextattr user small value m/eadir
	ls -ls m/ea*
}
mk f2.img -O 2; eas 40000; um
mk f2s.img -O 2 -b 4096 -f 512; eas 7000; um
mk f1.img -O 1; um
mk f1s.img -O 1 -b 4096 -f 512; um

snap() { mksnap_ffs m/.snap/$1 2>/dev/null || mksnap_ffs m m/.snap/$1; }
tree() {	# prefix n
	n=0; while [ $n -lt $2 ]; do mkdir -p m/$1$((n % 8)); rnd $(( (n * n * 137) % 150000 + 1 )) > m/$1$((n % 8))/$n; n=$((n + 1)); done
}
mks() {
	mk "$@"; tree a 150; rnd 9000000 > m/big; snap s1
	for n in 0 1 2; do rm -rf m/a$n; done; tree b 60
	dd if=/dev/random of=m/big bs=16384 seek=100 count=40 conv=notrunc 2>/dev/null
	snap s2; tree c 40; rm -rf m/b1 m/a3; echo tail >> m/f2; snap s3; tree e 10
	ls -lsi m/.snap; df -k m | tail -1
	for s in s1 s2 s3; do
		echo "$s $(sha256 -q m/.snap/$s)"
		sd=$(mdconfig -a -t vnode -o readonly -f m/.snap/$s); mkdir -p s; mount -r /dev/$sd s
		(cd s; find . -type f ! -path './.snap/*' -exec sha256 -r {} + | sort) > ${i%.img}.$s.sha
		umount s; mdconfig -d -u $sd
	done > ${i%.img}.snapsha
	cat ${i%.img}.snapsha; um
}
mks s2.img -O 2
mks s2s.img -O 2 -b 4096 -f 512
mks s1.img -O 1
mks s1s.img -O 1 -b 4096 -f 512
