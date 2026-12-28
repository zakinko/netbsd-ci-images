# expungecc.cmd: snapshots are made while others write files, and while removed files stay open
for o in log nolog; do say "==== $o"; nf -O2 -s 400m; mt -o $o; rm -f stop
for k in 1 2 3; do (i=0; mkdir /mnt/w$k; while [ ! -e stop ]; do i=$((i + 1)); dd if=/dev/zero of=/mnt/w$k/f$((i % 4)) bs=64k count=20 2> /dev/null; exec 5< /mnt/w$k/f$((i % 4)); rm /mnt/w$k/f$((i % 4)); mkdir -p /mnt/w$k/d; rmdir /mnt/w$k/d; exec 5<&-; done; say "worker $k $i rounds") & done
n=0; e=$(($(date +%s) + 60)); while [ $(date +%s) -lt $e ]; do for s in 0 1 2; do rm -f /mnt/s$s; fc fss$s /mnt/s$s > r; n=$((n + 1)); grep -v 'exit 0' r; done; done; : > stop; wait; say "$n snapshots"; rm -f /mnt/s?; rm -rf /mnt/w?; um; fs -n -f; done
