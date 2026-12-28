# ldv.cmd: removed files are discarded, on the qcow2 disk that offers discard
D=/dev/ld3d RD=/dev/rld3d; left() { dd if=$RD bs=64k 2> /dev/null | grep -ac MARKFREED; }
dmesg | grep 'ld3\|virtio' | head -20; nf -O2; mt -o discard; yes MARKFREED | head -65536 > /mnt/f; sync; say "lines on the disk $(left)"; rm /mnt/f; sync; sleep 3; say "lines after rm $(left)"; say "one file done"
for k in 1 2 3 4; do (i=0; while [ $i -lt 200 ]; do i=$((i + 1)); yes MARKFREED | head -$((i * 97 % 9000)) > /mnt/f$k.$((i % 7)); rm -f /mnt/f$k.$(((i + 3) % 7)); [ $((i % 9)) != 0 ] || sync; done) & done; wait; rm -f /mnt/f*; sync; sleep 3; say "lines after 4 times 200 files $(left)"
vmstat -mW | grep -E '^kmem-0(0016|0032|0064|0128|0256) ' | head; um; fs -n -f; dmesg | tail -3
