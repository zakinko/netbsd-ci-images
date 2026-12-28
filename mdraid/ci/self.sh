#!/bin/sh
# self.sh first last [images]: the tests of NetBSD alone; first and last are
# the seeds of hostile.sh
O="-q -i vm/guestkey -o ServerAliveInterval=20 -o IdentitiesOnly=yes
-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null"
bad='panic: |ASan: |lock error|assertion .* failed'

ssh $O -p 22943 root@127.0.0.1 sh -s >self.log 2>&1 <<X
cd /root/t; PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
if [ -n "${3:-}" ]; then
	sh netbsd/tests/images.sh tests/vectors w; echo "images: exit \$?"
	sh netbsd/tests/ffs.sh tests/vectors w; echo "ffs: exit \$?"
fi
sh netbsd/tests/hostile.sh /root/hostile $1 $2; echo "hostile: exit \$?"
echo ALLDONE
X
grep -E '^bad|: exit|started, |tests, ' self.log | tail -30
sed -n 's/^[0-9][0-9]* .*: //p' self.log | sort | uniq -c
grep -aE -A25 "$bad" vm/n.log | head -60

fail=0
[ "$(tail -1 self.log)" = ALLDONE ] || { echo "cut short"; fail=1; }
if grep ': exit' self.log | grep -vq 'exit 0$'; then fail=1; fi
[ "$(grep -cE '^[0-9]+ .*: (written|read-only|not started)$' self.log)" = \
    $(($2 - $1 + 1)) ] || { echo "not all of the seeds"; fail=1; }
if grep -qaE "$bad" vm/n.log; then fail=1; fi
exit $fail
