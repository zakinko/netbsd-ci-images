#!/bin/bash
# What a kernel log complains of.
p='KASAN|UBSAN|WARNING:|BUG:|BUG at|Oops|possible circular|possible recursive|inconsistent lock|suspicious RCU|INFO: task .* blocked|soft lockup|general protection|Kernel panic|hammer2.*(error|fail|corrupt|CHECK|bad)|I/O error'
n=$(grep -acE "$p" $1)
echo "kernel log $1: $n lines of complaint"
grep -aE "$p" $1 | sed 's/^\[[^]]*\] *//' | sort | uniq -c | sort -rn | head -${2:-25} | cut -c1-200
grep -aE 'ERR\(0[01]\)->allocated +[1-9]' $1 | head -5
exit 0
