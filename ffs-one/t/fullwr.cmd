# fullwr.cmd: a file with indirect blocks is overwritten until the copies for a snapshot have used the space: is everything there that was written
# with success, and what do later writes say? Every other block, as a
# write of 64K copies only one of them. U: 1 2, L: log nolog, SY: more arguments for dd
i=0; while [ $i -lt 1024 ]; do echo abcdefg; i=$((i + 1)); done > pat; want=$(cksum < pat)
for u in ${U:-1 2}; do for l in ${L:-nolog log}; do say "==== UFS$u $l"; nf -O$u -s 64m; mt -o $l; dd if=/dev/zero of=/mnt/old bs=64k count=600 2> /dev/null; dd if=/dev/zero of=/mnt/big bs=64k count=32 2> /dev/null; sync; fc fss0 /mnt/s0; : > good; bad=0
for f in old:0:4800 old:1:4800 big:0:256 big:1:256; do i=${f#*:}; i=${i%:*}; while [ $i -lt ${f##*:} ]; do if dd $SY if=pat of=/mnt/${f%%:*} bs=8k count=1 seek=$i conv=notrunc > /dev/null 2>&1; then echo "${f%%:*} $i" >> good; else bad=$((bad + 1)); fi; i=$((i + 2)); done; done
say "writes that failed: $bad, with success: $(wc -l < good)"; df -k /mnt | tail -1; um || um; mt -o $l; n=0; first=; while read f i; do [ "$(dd if=/mnt/$f bs=8k count=1 skip=$i 2> /dev/null | cksum)" = "$want" ] || { n=$((n + 1)); first=${first:-$f $i}; }; done < good; say "success, but the data is not there: $n (first: $first)"; um; fs -n -f; done; done
