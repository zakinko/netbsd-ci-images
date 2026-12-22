#!/bin/sh
# content.sh DIR: 読みの試験に使う木を DIR に作る。中身は種と大きさだけで決まる。
set -u
cd "$1" || exit 1
gen() { # 種 大きさ
	dd if=/dev/zero bs=65536 count=$((($2 + 65535) / 65536)) 2>/dev/null |
	openssl enc -aes-128-ctr -nosalt -K 000102030405060708090a0b0c0d0e0f \
	    -iv "$(printf %032x "$1")" 2>/dev/null | head -c "$2"
}
rep() { # 文字 個数
	awk -v c="$1" -v n="$2" 'BEGIN { for (i = 0; i < n; i++) printf "%s", c }'
}
mkdir size hole dir link dev meta
s=0
for n in 0 1 511 512 513 1023 1024 1025 2048 4095 4096 4097 8191 8192 8193 \
    12287 16384 49151 49152 49153 65536 98303 98304 98305 106496 196609 \
    786432 786433 1048577 ${BIGSIZES:-9000001 20000003}; do
	s=$((s + 1)); gen $s $n > size/$n
done
# 穴。先頭、途中、末尾、二段と三段の間接 block の先
gen 100 5000 | dd of=hole/head bs=1 seek=100000 conv=notrunc 2>/dev/null
gen 101 8192 > hole/mid; gen 102 8192 | dd of=hole/mid bs=8192 seek=40 conv=notrunc 2>/dev/null
gen 103 3000 > hole/tail; dd if=/dev/null of=hole/tail bs=1 seek=300000 2>/dev/null
gen 104 70000 | dd of=hole/far bs=65536 seek=${FARSEEK:-600} conv=notrunc 2>/dev/null
# 深い directory
(cd dir; i=0; while [ $i -lt ${DEPTH:-60} ]; do mkdir d$i; cd d$i; echo $i > f; i=$((i + 1)); done)
# 多い entry。三つに一つ消して空きを残す
mkdir dir/many; i=0
while [ $i -lt ${MANY:-2500} ]; do echo $i > dir/many/entry-number-$i; i=$((i + 1)); done
i=0; while [ $i -lt ${MANY:-2500} ]; do rm dir/many/entry-number-$i; i=$((i + 3)); done
mkdir dir/empty dir/names
for n in 1 2 3 4 5 63 254 255; do echo $n > "dir/names/$(rep n $n)"; done
echo utf8 > "dir/names/日本語のファイル名"; echo sp > "dir/names/a b  c"
# symlink。60 と 120 が inode に入るかの境
for n in 1 2 58 59 60 61 118 119 120 121 500 1000; do ln -s "$(rep l $n)" link/$n; done
ln -s ../size/8193 link/rel
echo hard > link/h1; ln link/h1 link/h2; ln link/h1 meta/h3
mkfifo dev/fifo
mknod dev/c c 2 3; mknod dev/cbig c 325 70000; mknod dev/b b 1 9
for m in 0000 0644 0755 1777 2755 4755 6711; do echo $m > meta/m$m; chmod $m meta/m$m; done
echo o > meta/own; chown 1234:4321 meta/own; echo o > meta/ownbig; chown 4000000000:3000000000 meta/ownbig
echo t > meta/old; touch -h -t 196001020304.05 meta/old
echo t > meta/new; touch -h -t 203701020304.05 meta/new
