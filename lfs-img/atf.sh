# atf.sh: /usr/tests/fs/lfs と、fs/vfs の lfs の分を、入れてある librumpfs_lfs で走らせる
O=/var/shm/out; mkdir -p $O; mount -t tmpfs tmpfs /tmp; chmod 1777 /tmp
for d in lfs vfs; do
	cd /usr/tests/fs/$d; atf-run > $O/$d.raw 2> $O/$d.err; echo "T atf $d run $?"
	[ $d = lfs ] || { grep -E 'tc-(start|end).*lfs_|tp-|tps' $O/$d.raw > $O/x; mv $O/x $O/$d.raw; }
	for s in passed failed skipped expected_; do echo "T atf $d $s $(grep -c "tc-end.*, $s" $O/$d.raw)"; done
	grep 'tc-end' $O/$d.raw | grep -v ', passed' | sed "s/^/T atf $d /" | cut -c1-200
done
