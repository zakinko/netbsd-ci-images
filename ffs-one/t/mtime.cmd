# mtime.cmd: one test of fs/vfs, N times. It has nothing to do with ffs, and failed once
i=0; f=0; while [ $i -lt ${N:-100} ]; do i=$((i + 1)); echo $i; (cd /usr/tests/fs/vfs; ./t_mtime_otrunc -r /var/shm/r msdosfs_otrunc_mtime_update) > /dev/null 2>&1; grep -q ^passed /var/shm/r || { f=$((f + 1)); say "$i $(cat /var/shm/r)"; }; done; say "failed $f of $i"
