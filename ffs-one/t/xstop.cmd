# xstop.cmd: CASE stop: extattrctl stop without a start; ro: update to read-only without -o extattr; cc: many at once
A=/mnt/.attribute; nf -O1 -s 48m; mt; case $CASE in
stop) extattrctl stop /mnt; say "stop $?"; extattrctl stop /mnt; say "stop $?";;
ro) mkdir -p $A/user $A/system; echo a > /mnt/a; um; mt -o extattr; mt -u -r; mount | grep ' /mnt '; extattrctl stop /mnt; say "stop $?"; mt -u -w; extattrctl stop /mnt; say "stop $?"; extattrctl start /mnt; say "start $?"; extattrctl stop /mnt; say "stop $?";;
cc) mkdir -p $A/user; for k in 1 2 3 4; do (i=0; while [ $i -lt 200 ]; do extattrctl stop /mnt; i=$((i + 1)); done > /dev/null 2>&1; say "$k done") & done; wait;;
esac; um; fs -n -f
