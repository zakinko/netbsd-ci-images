# On a BSD: keep changing the filesystem at $1, until the machine is stopped.
m=$1; n=0
rnd() { dd if=/dev/urandom bs=$1 count=1 2> /dev/null; }
(while :; do sync; sleep 1; done) &
while :; do
	n=$((n + 1)); rnd $((n * 7919 % 150000 + 1)) > $m/k$((n % 40))
	[ -e $m/big ] && dd if=/dev/urandom of=$m/big bs=4096 seek=$((n * 37 % 2000)) count=2 conv=notrunc 2> /dev/null
	[ $((n % 5)) = 0 ] && { mkdir -p $m/v$n/w; rnd 3000 > $m/v$n/w/x; rm -rf $m/v$((n - 50)); }
	[ $((n % 11)) = 0 ] && rm -rf $m/a$((n / 11)) $m/c$((n / 11 % 8))/$((n % 40))
done
