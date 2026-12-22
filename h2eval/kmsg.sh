#!/bin/bash
# What a kernel log complains of.
p='KASAN|UBSAN|WARNING:|BUG:|BUG at|Oops|possible circular|possible recursive|inconsistent lock|suspicious RCU|INFO: task .* blocked|soft lockup|general protection|Kernel panic|hammer2.*(error|fail|corrupt|CHECK|bad)|I/O error'
# The first is about the host's processor, the others are the module's debug.
q='Speculative Return Stack|wokeup error|vget failed|sync_pmp.*relock'
n=$(grep -aE "$p" $1 | grep -avcE "$q")
echo "kernel log $1: $n lines of complaint"
grep -aE "$p" $1 | grep -avE "$q" | sed 's/^\[[^]]*\] *//' | sort | uniq -c | sort -rn | head -${2:-25} | cut -c1-200
grep -aE 'ERR\(0[01]\)->allocated +[1-9]' $1 | head -5
exit 0
