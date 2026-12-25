# directory の block を読む者がいる横で checkpoint を繰り返す
newfs_lfs -F -B 131072 "$@" /dev/r${D}d
mount -t lfs /dev/${D}d /mnt
mkdir /mnt/d
for i in $(jot 3000); do : > /mnt/d/f$i; done
for j in 1 2 3; do ( while :; do find /mnt/d -name x$j; done ) & P="$P $!"; done
( i=0; while :; do : > /mnt/d/n$i; rm -f /mnt/d/n$((i - 50)); i=$((i + 1)); done ) & P="$P $!"
for i in $(jot 60); do sync; sleep 1; done
kill $P; wait
dmesg | grep busyckp | sort | uniq -c | sort -rn | head -20 | sed 's/^/T busy /' > /dev/console
