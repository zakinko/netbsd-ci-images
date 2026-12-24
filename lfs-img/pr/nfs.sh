# nfs.sh  loopback の NFS。読んでから書いた page が server に届くか (2020-10 の uvm_bio.c 1.122 の試験)
# root は read-only。書く所だけ写して被せる
for d in etc var/run var/db; do mkdir -p /var/shm/r/$d; cp -Rp /$d/. /var/shm/r/$d/; mount -t null /var/shm/r/$d /$d; done
S=${D}d; newfs -I "$@" /dev/r$S | tail -1; mount /dev/$S /mnt; mkdir /mnt/e; chmod 777 /mnt/e
say() { echo "T $*" > /dev/console; }
ifconfig lo0 127.0.0.1; hostname t; echo '127.0.0.1 localhost t' > /etc/hosts
echo '/mnt -alldirs -maproot=root 127.0.0.1' > /etc/exports
mkdir -p /var/run /var/db; touch /var/db/mountdtab; : > /var/run/rpcbind.lock; rpcbind; sleep 1; mountd; nfsd -tun 4; sleep 2
mkdir /var/shm/n; 
for w in 2048 8192 32768; do for r in 1 2 3; do
	mount -t nfs -o "-r=$w,-w=$w" 127.0.0.1:/mnt/e /var/shm/n || { say mount failed; continue; }
	cd /var/shm/n; rm -f *; db=t.sqlite; q=/usr/bin/sqlite3
	$q $db 'create table t(x text, i integer primary key autoincrement)'
	$q $db 'insert into t (x) values ("abcdefghijklmnopqrstuvwxyz")'
	x=$($q $db 'select * from t;'); sync; sleep 1; y=$($q /mnt/e/$db 'select * from t;')
	a=ok; [ "$x" = "$y" ] || a="FAIL client '$x' server '$y'"
	dd if=/dev/zero of=f bs=64k count=16 2>/dev/null; sync; b=ok
	for i in $(jot 40); do cat f > /dev/null; o=$(((i * 26077) % 1048000)); printf "%06d" $i | dd of=f bs=1 seek=$o conv=notrunc 2>/dev/null; done
	c1=$(cksum < f); cd /; umount /var/shm/n; c2=$(cksum < /mnt/e/f); [ "$c1" = "$c2" ] || b=FAIL
	say "nfs w=$w $r sqlite $a, rewrite $b"
done; done
