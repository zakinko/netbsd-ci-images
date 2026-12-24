#!/bin/sh
# ゲストの中で root として走る: newtest.sh <版>: まだ木に無い ATF の試験を一つずつ走らせる。
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
T=/root/p/ck/$1/t_wapbl_foreign; W=/root/p/w; chmod +x $T
for c in $($T -l | sed -n 's/^ident: //p'); do
	rm -rf "${W:?}"; mkdir $W; cd $W || exit 1
	$T -r $W/res $c > out 2>&1; echo "NEW $1 $c: $(cat res | tr '\n' ' ')"; grep 'Check failed' out
done
