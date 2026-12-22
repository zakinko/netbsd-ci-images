# FreeBSD: look at what Linux left.  In ck/*.img, with ck/*.sha from Linux
# (the live files) and *.snapsha, *.sN.sha from fbsd-mk.sh.
mkdir -p m s
for i in ck/*.img; do
	[ -e $i ] || continue
	b=$(basename $i .img); o=${b#*-}; echo "R == $b"
	md=$(mdconfig -a -t vnode -f $i)
	dumpfs /dev/$md > d.txt 2>&1 || true
	echo "R   dumpfs: $(grep -E 'metadata|check|clean' d.txt | head -3 | tr -s '\n\t ' ' ' | cut -c1-200)"
	fsck_ffs -fn /dev/$md > o.txt 2>&1; echo "R   fsck -fn $? lines $(wc -l < o.txt)"
	grep -vE '^\*\*|files, |^$' o.txt | sed 's/[0-9][0-9]*/N/g' | sort | uniq -c | sort -rn | head -6 | sed 's/^/R     /'
	case $b in crash*) fsck_ffs -fy /dev/$md > o.txt 2>&1; echo "R   fsck -fy $?"; fsck_ffs -fn /dev/$md > o.txt 2>&1; echo "R   again fsck -fn $? lines $(wc -l < o.txt)" ;; esac
	if mount /dev/$md m 2> e.txt; then
		if [ -e ck/$b.sha ]; then (cd m; sed 's/  */ /' ../ck/$b.sha | while read h f; do [ "$(sha256 -q "$f" 2>/dev/null)" = $h ] || echo "$f"; done) > df.txt; echo "R   mounted, live files that differ: $(wc -l < df.txt) of $(wc -l < ck/$b.sha)"; fi
		if [ -e $o.snapsha ]; then
			while read n h; do
				echo "R   $n: device $([ "$(sha256 -q m/.snap/$n)" = $h ] && echo same || echo DIFFERS)"
				sd=$(mdconfig -a -t vnode -o readonly -f m/.snap/$n)
				fsck_ffs -fn /dev/$sd > o.txt 2>&1; echo "R   $n: fsck -fn $? lines $(wc -l < o.txt)"
				if mount -r /dev/$sd s 2> e.txt; then
					(cd s; find . -type f ! -path './.snap/*' -exec sha256 -r {} + | sort) > n.sha 2>&1
					echo "R   $n: files $(wc -l < n.sha), lines that differ $(diff $o.$n.sha n.sha | grep -c '^[<>]')"
					umount s
				else echo "R   $n: mount: $(head -1 e.txt)"; fi
				mdconfig -d -u $sd
			done < $o.snapsha
			# write and remove here too, then the snapshots, and check again
			echo more >> m/f1; dd if=/dev/zero of=m/big bs=16384 count=50 conv=notrunc 2>/dev/null; sync
			echo "R   after writing on FreeBSD: $(while read n h; do [ "$(sha256 -q m/.snap/$n)" = $h ] && echo $n same || echo $n DIFFERS; done < $o.snapsha | tr '\n' ' ')"
			rm -f m/.snap/s2; sync
			echo "R   after removing s2: $(while read n h; do [ $n = s2 ] || { [ "$(sha256 -q m/.snap/$n)" = $h ] && echo $n same || echo $n DIFFERS; }; done < $o.snapsha | tr '\n' ' ')"
			rm -f m/.snap/s1 m/.snap/s3; sync
			umount m; fsck_ffs -fn /dev/$md > o.txt 2>&1; echo "R   all snapshots removed: fsck -fn $? lines $(wc -l < o.txt)"
			grep -vE '^\*\*|files, |^$' o.txt | sed 's/[0-9][0-9]*/N/g' | sort | uniq -c | sort -rn | head -6 | sed 's/^/R     /'
		else
			lsextattr user m/eadir 2>/dev/null | sed 's/^/R   ea /'
			umount m
		fi
	else echo "R   mount: $(head -1 e.txt)"; dmesg | tail -2 | sed 's/^/R     /'; fi
	mdconfig -d -u $md; rm -f $i
done
true
