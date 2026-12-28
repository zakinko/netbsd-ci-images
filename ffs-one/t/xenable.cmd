# xenable.cmd: extattrctl enable and disable
F=/mnt/md5; nf -O1 -s 48m; mt; extattrctl initattr -p /mnt 16 $F; say "initattr $?"; echo a > /mnt/a; ln $F /mnt/other
[ -z "$BEFORE" ] || { say "before a start:"; for c in 3 4; do ec /mnt $c; done; extattrctl enable /mnt user md5 $F; say "enable $?"; extattrctl disable /mnt user md5; say "disable $?"; }
mkdir -p /mnt/.attribute; extattrctl start /mnt; say "start $?"; extattrctl enable /mnt user md5 $F; say "enable $?"; extattrctl enable /mnt user md5 $F; say "enable again $?"; extattrctl enable /mnt user two /mnt/other; say "enable the same file by its other name $?"
setextattr user md5 hello /mnt/a; say "get: $(getextattr -q user md5 /mnt/a 2>&1)"; extattrctl disable /mnt user md5; say "disable $?"; extattrctl disable /mnt user md5; say "disable again $?"; say "get: $(getextattr -q user md5 /mnt/a 2>&1)"
extattrctl disable /mnt user two; for c in 3 4; do ec /mnt $c; done; extattrctl enable /mnt user md5 $F; say "enable $?"; say "get: $(getextattr -q user md5 /mnt/a 2>&1)"
extattrctl enable /mnt user none /mnt/none; say "enable a file that is not there $?"; extattrctl enable /mnt user dir /mnt; say "enable a directory $?"; extattrctl enable /mnt user junk /mnt/a; say "enable a file without a header $?"
rm -f stop; (n=0; while [ ! -e stop ]; do setextattr user md5 x /mnt/a; getextattr -q user md5 /mnt/a; n=$((n + 1)); done > /dev/null 2>&1; say "reader $n rounds") & i=0; while [ $i -lt 200 ]; do extattrctl disable /mnt user md5; extattrctl enable /mnt user md5 $F; i=$((i + 1)); done; say "200 times disable and enable"; : > stop; wait
extattrctl stop /mnt; say "stop $?"; extattrctl enable /mnt user md5 $F; say "enable after stop $?"; um; fs -n -f
