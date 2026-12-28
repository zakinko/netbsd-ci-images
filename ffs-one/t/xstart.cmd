# xstart.cmd: extattrctl start on UFS1 with one attribute, stop, start, removed attribute files, many attribute files
A=/mnt/.attribute; init() { extattrctl initattr -p /mnt 16 $A/user/$1; }; nf -O1 -s 48m; mt; mkdir -p $A/user $A/system; init md5; echo a > /mnt/a; ln /mnt/a /mnt/b
extattrctl start /mnt; say "start $?"; setextattr user md5 hello /mnt/a; say "get by the other name: $(getextattr -q user md5 /mnt/b)"; extattrctl stop /mnt; say "stop $?"; getextattr -q user md5 /mnt/a; say "get after stop $?"
for n in 1 2 3 4; do init n$n; done; rm $A/user/n1 $A/user/n3; extattrctl start /mnt; say "start $?"; for n in md5 n2 n4; do setextattr user $n v$n /mnt/a; say "get $n: $(getextattr -q user $n /mnt/a)"; done; extattrctl stop /mnt
i=0; while [ $i -lt 60 ]; do init long_name_of_an_attribute_$i; i=$((i + 1)); done; ls -ld $A/user; extattrctl start /mnt; say "start with 63 files $?"
g=0; i=0; while [ $i -lt 60 ]; do setextattr user long_name_of_an_attribute_$i v$i /mnt/a && [ "$(getextattr -q user long_name_of_an_attribute_$i /mnt/a)" = v$i ] && g=$((g + 1)); i=$((i + 1)); done; say "$g of 60 can be read"
rm -f stop; for k in 1 2; do (n=0; while [ ! -e stop ]; do setextattr user md5 v$k /mnt/a; getextattr -q user md5 /mnt/a; n=$((n + 1)); done > /dev/null 2>&1; say "reader $k $n rounds") & done
i=0; while [ $i -lt 100 ]; do extattrctl stop /mnt; extattrctl start /mnt; i=$((i + 1)); done; say "100 times stop and start"; : > stop; wait; um; fs -n -f
nf -O1 -s 48m; mt; extattrctl start /mnt; say "start without .attribute $?"; um; mt -o extattr; um; mkdir -p x; mt; mkdir -p $A/user; um; mt -o extattr; say "empty .attribute/user"; um; fs -n -f
