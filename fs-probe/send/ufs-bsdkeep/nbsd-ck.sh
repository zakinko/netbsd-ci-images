# NetBSD: the same as fbsd-ck.sh
mkdir -p m s
# the hash of snapshot $1, which cannot be opened, only attached
sh1() { fssconfig -c fss2 m m/.snap/$1 && dd if=/dev/rfss2 bs=64k 2>/dev/null | cksum -a sha256 -n | cut -d' ' -f1; fssconfig -u fss2; }
h() { cksum -a sha256 -n "$1" 2>/dev/null | cut -d' ' -f1; }
lines() { grep -vE '^\*\*|files, |^$' o.txt | sed 's/[0-9][0-9]*/N/g' | sort | uniq -c | sort -rn | head -6 | sed 's/^/R     /'; }
for i in ck/*.img; do
	[ -e $i ] || continue
	b=$(basename $i .img); o=${b#*-}; echo "R == $b"
	vnconfig -c vnd0 $i
	echo "R   dumpfs: $(dumpfs /dev/rvnd0d 2>&1 | grep -iE 'quota|flags' | head -3 | tr -s '\n\t ' ' ' | cut -c1-200)"
	fsck_ffs -fn /dev/rvnd0d > o.txt 2>&1; echo "R   fsck -fn $? lines $(wc -l < o.txt)"; lines
	case $o in nq*)	fsck_ffs -fy /dev/rvnd0d > o.txt 2>&1; echo "R   fsck -fy $?"; lines
		fsck_ffs -fn /dev/rvnd0d > o.txt 2>&1; echo "R   again fsck -fn $?"; lines ;; esac
	case $b in crash*) fsck_ffs -fy /dev/rvnd0d > o.txt 2>&1; echo "R   fsck -fy $?"; fsck_ffs -fn /dev/rvnd0d > o.txt 2>&1; echo "R   again fsck -fn $? lines $(wc -l < o.txt)" ;; esac
	if mount /dev/vnd0d m 2> e.txt; then
		if [ -e ck/$b.sha ]; then (cd m; while read x f; do [ "$(h "$f")" = $x ] || echo "$f"; done < ../ck/$b.sha) > df.txt; echo "R   mounted, live files that differ: $(wc -l < df.txt) of $(wc -l < ck/$b.sha)"; fi
		[ $o = n0 ] && (cd m; ls -lnd f3 meta1 meta2 new1 new2 nd1) 2>/dev/null | sed "s/^/R   /"
		if [ -e $o.snapsha ]; then
			while read n x; do
				echo "R   $n: device $([ "$(sh1 $n)" = $x ] && echo same || echo DIFFERS)"
				fssconfig -c fss1 m m/.snap/$n
				fsck_ffs -fn /dev/rfss1 > o.txt 2>&1; echo "R   $n: fsck -fn $? lines $(wc -l < o.txt)"; lines
				if mount -r /dev/fss1 s 2> e.txt; then
					(cd s; find . -type f ! -path './.snap/*' -exec cksum -a sha256 -n {} + | sort) > n.sha 2>&1
					echo "R   $n: files $(wc -l < n.sha), lines that differ $(diff $o.$n.sha n.sha | grep -c '^[<>]')"
					umount s
				else echo "R   $n: mount: $(head -1 e.txt)"; fi
				fssconfig -u fss1
			done < $o.snapsha
			echo more >> m/f1; dd if=/dev/zero of=m/big bs=16384 count=50 conv=notrunc 2>/dev/null; sync
			echo "R   after writing on NetBSD: $(while read n x; do [ "$(sh1 $n)" = $x ] && echo $n same || echo $n DIFFERS; done < $o.snapsha | tr '\n' ' ')"
			rm -f m/.snap/s2; sync
			echo "R   after removing s2: $(while read n x; do [ $n = s2 ] || { [ "$(sh1 $n)" = $x ] && echo $n same || echo $n DIFFERS; }; done < $o.snapsha | tr '\n' ' ')"
			rm -f m/.snap/s1 m/.snap/s3; sync; umount m
			fsck_ffs -fn /dev/rvnd0d > o.txt 2>&1; echo "R   all snapshots removed: fsck -fn $? lines $(wc -l < o.txt)"; lines
		else umount m; fi
	else echo "R   mount: $(head -1 e.txt)"; fi
	vnconfig -u vnd0; rm -f $i
done
true
