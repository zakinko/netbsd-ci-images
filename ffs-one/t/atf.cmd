# atf.cmd: the tests of fs/ffs, fs/vfs, fs/lfs and of fsck_ffs with the rump libraries and the fsck_ffs of this variant
mount -t tmpfs -o -s1500m tmpfs /tmp; for d in $DIRS; do cd /usr/tests/$d; atf-run 2> /var/shm/err | atf-report -o ticker:- | sed "s/^/$(basename $d): /; s/ \[[0-9.]*s\]//"; done
# ONE=<program>:<case>: the output of that case, and what fsck_ffs says about its image
[ -z "$ONE" ] || { mkdir -p /var/shm/one; cd /var/shm/one; p=${ONE%:*}; /usr/tests/fs/ffs/$p -s /usr/tests/fs/ffs -r r ${ONE#*:} 2>&1 | sed 's/^/   /'; cat r; ls -l; cp fsimage a; fsck_ffs -nf -F a; fsck_ffs -yf -F a; cmp -l fsimage a | head -200; dumpfs -F fsimage | sed -n 1,60p; dumpfs -i -F fsimage | grep -v 'mode *0' | head -40; }
