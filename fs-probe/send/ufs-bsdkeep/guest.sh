# Inside the VM.  guest.sh <dir of out> <kernel>: every out/img/*.img in turn.
O=$1 k=$2; P=$(cd "$(dirname "$0")" && pwd); M=/tmp/ufs-m; mkdir -p $M; res=$O/$k.txt
r() { echo "R $*" | tee -a $res; }
mnt() { mount -t ufs -o loop,ufstype=$ty${2:+,$2} $1 $M 2>&1 | head -2; mountpoint -q $M; }
st() { awk -v m=$M '$2 == m { split($4, a, ","); print a[1] }' /proc/mounts; }
info() { python3 $P/ufsinfo.py "$@" 2>&1 | while read l; do r "    $l"; done; }
lst() { (cd $M; find . -type f ! -path './.snap/*' -exec sha256sum {} + | sort); }
dmesg -C
for i in $O/img/*.img; do
	b=$(basename $i .img); r "== $k $b"
	case $b in *1*|n0) ty=44bsd ;; *) ty=ufs2 ;; esac
	info sb $i
	info ino $i meta1 old1 old1/x eas eab eaw ealink eafifo d 2>&1
	if ! mnt $i; then r "  no mount: $(dmesg | tail -2 | tr '\n' ' ')"; continue; fi
	r "  mounted $(st)"
	if [ $(st) = ro ]; then
		mount -o remount,rw $M 2>/dev/null; r "  remount rw: exit $? $(st)"; r "  dmesg: $(dmesg | grep -iE 'ufs:|ufs_' | tail -2 | tr '\n' ' ')"
	fi
	[ $(st) = rw ] || { umount $M; continue; }
	r "  times: $(stat -c '%n %x %y' $M/meta1 | sed "s,$M/,,")"
	chmod 600 $M/meta1; chown 70000:70001 $M/meta2; touch -d '2026-05-06 07:08:09.123456789' $M/meta3
	[ -e $M/eas ] && { r "  links: $(readlink $M/ealink) $(readlink $M/ealink2)"; r "  blocks free $(stat -f -c %f $M)"
		for x in ealink eas eab eaw eafifo; do unlink "${M:?}/${x:?}"; sync; r "  removed $x: blocks free $(stat -f -c %f $M)"; done; rmdir $M/eadir; }
	(cd /tmp/ufs-m && find old1 old2 old3 -depth -type d -exec rmdir {} \;); sync
	for n in 1 2 3 4 5 6 7 8 9; do head -c 1234 /dev/urandom > $M/new$n; mkdir $M/nd$n; done
	ln -s f1 $M/nl; ln -s $(printf 'x%.0s' $(seq 200)) $M/nll; mknod $M/np p
	head -c 3000000 /dev/urandom > $M/big2; head -c 5000 /dev/urandom >> $M/f2
	dd if=/dev/urandom of=$M/f3 bs=5000 seek=100 count=30 conv=notrunc 2>/dev/null
	truncate -s 2500000 $M/f3; truncate -s 100 $M/f1
	for x in $M/.snap/s[123]; do	# must be refused, and reading must not touch it
		[ -e $x ] || continue
		cat $x > /dev/null; e=; echo x 2>/dev/null >> $x || e="$e append"; truncate -s 100 $x 2>/dev/null || e="$e truncate"
		unlink $x 2>/dev/null || e="$e unlink"; chmod 600 $x 2>/dev/null || e="$e chmod"; ln $x $M/hl 2>/dev/null || e="$e link"
		mv $x $M/mv 2>/dev/null || e="$e rename"; r "  $(basename $x): refused$e"
	done
	case $b in *full) dd if=/dev/zero of=$M/fill bs=64k count=$(( $(stat -f -c '%a * %S' $M) / 65536 - 30 )) 2>&1 | grep -v rec; sync; r "  filled: $(stat -f -c '%f of %S' $M)" ;; esac
	python3 $P/work.py $M ${WORK:-200} ${SEED:-1} 2>&1 | tail -3 | while read l; do r "  work: $l"; done
	case $b in f*)	# growing a file that runs out of space halfway must leave it as it was
		bs=$(python3 $P/ufsinfo.py sb $i | sed 's/.*bsize=\([0-9]*\).*/\1/'); truncate -s 100 $M/f1
		dd if=/dev/zero of=$M/fill bs=64k 2>/dev/null; truncate -s -$((bs * 2)) $M/fill; sync
		x=$(stat -c '%s %b' $M/f1); truncate -s 5000000 $M/f1 2>/dev/null; r "  grow exit $? size, blocks $x -> $(stat -c '%s %b' $M/f1)"
		unlink $M/fill ;;
	esac
	sync; echo 3 > /proc/sys/vm/drop_caches; r "  still $(st), $(stat -f -c '%f free' $M)"; lst > $O/$k-$b.sha
	umount $M || r "  umount failed"
	info hash $i; info sb $i
	info ino $i meta1 meta2 meta3 new1 new2 new3 new4 nd1 nd2 nd3 nl old4
	mnt $i ro && { lst | cmp -s - $O/$k-$b.sha && r "  read back same" || r "  READ BACK DIFFERS"; umount $M; }
	r "  dmesg: $(dmesg -c | grep -iE 'ufs:|ufs_|KASAN|UBSAN|WARNING|BUG|Oops|lock|I/O error' | grep -viE 'locks held|Command line|loop: module' | head -4 | tr '\n' ' ')"
done
# what is wrong on purpose, kernel with the check hashes only
if [ -d $O/bad ] && [ $k != base ]; then
	for i in $O/bad/*.img; do
		b=$(basename $i .img); r "== $k bad $b"; ty=ufs2; dmesg -C
		mnt $i || { r "  no mount"; continue; }
		r "  mounted $(st), f1 $(sha256sum < $M/f1 2>&1 | cut -c1-8), ls $(ls $M 2>/dev/null | wc -l)"
		[ $(st) = rw ] || { mount -o remount,rw $M 2>/dev/null; r "  remount rw exit $? $(st)"; }
		for n in 1 2 3; do mkdir $M/w$n && head -c 300000 /dev/urandom > $M/w$n/x; done 2>&1 | head -2
		sync; r "  after writing $(st)"; umount $M
		dmesg | grep -iE 'ufs|KASAN|UBSAN|BUG' | grep -v 'Command line' | head -4 | while read l; do r "    | $l"; done
		info hash $i
	done
fi
# a snapshot that cannot be used: the fs has to stay read-only
if [ $k = snap ] && [ -e $O/badsnap.img ]; then
	r "== snap badsnap"; ty=ufs2; dmesg -C; mnt $O/badsnap.img; r "  mounted $(st)"
	mount -o remount,rw $M 2>/dev/null; r "  remount rw exit $? $(st)"; umount $M
	dmesg | grep -i ufs | head -4 | while read l; do r "    | $l"; done
	for i in swap swapno; do	# with snapshots and without
		mnt $O/$i.img; dd if=/dev/zero of=$M/sw bs=1M count=8 2>/dev/null; chmod 600 $M/sw; sync; mkswap $M/sw > /dev/null
		e=$(swapon $M/sw 2>&1); r "  $i: swapon exit $? $e"; swapoff $M/sw 2>/dev/null; umount $M
	done
fi
r "done $k"
