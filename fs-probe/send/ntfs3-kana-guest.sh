#!/bin/sh
# ntfs3 の volume label を、disk にあるもの (ntfslabel) と kernel が返すもの
# (/proc/fs/ntfs3/<dev>/label と FS_IOC_GETFSLABEL) で、byte のまま突き合わせる。
#   ntfs3-kana-guest.sh <out> <name>
out=$1 name=$2
w=/run/w
mkdir -p $out $w && mount -t tmpfs -o size=1g none $w && mkdir $w/m
sum=$out/$name.txt; : > $sum
note() { printf '%s\n' "$*" | tee -a $sum; }
note "# $name kernel $(uname -r) $(uname -v)"
dmesg -C
nm() {
	mount -i -t ntfs3 ${2:+-o $2} $1 $w/m 2> $w/mnt.err && [ "$(awk -v m=$w/m '$2 == m { print $3 }' /proc/mounts | tail -1)" = ntfs3 ] || { note "!! mount of $1 ($2) failed: $(cat $w/mnt.err)"; exit 1; }
}
truncate -s 64M $w/d.raw; echo 'type=7' | sfdisk -q $w/d.raw
l=$(losetup -f -P --show $w/d.raw); mkntfs -Q -q -L T ${l}p1 > /dev/null 2>&1
lp=/proc/fs/ntfs3/$(basename ${l}p1)/label

# 書いた byte 列 ($w/want) と、/proc、GETFSLABEL、ntfslabel が返すものを比べる。
# 長さは byte、chars は UTF-8 として数えた文字数、utf8 は正しい UTF-8 か。
cat > $w/cmp.py << 'EOF'
import fcntl, sys
want, got, how = open(sys.argv[1], 'rb').read(), open(sys.argv[2], 'rb').read(), sys.argv[3]
def desc(b):
	try:
		return '%d bytes, %d chars, utf8 ok' % (len(b), len(b.decode('utf-8')))
	except UnicodeDecodeError as e:
		return '%d bytes, NOT utf8 (bad at byte %d), tail %s' % (len(b), e.start, b[-4:].hex())
same = 'same' if got == want else ('prefix of written' if want.startswith(got) else 'differs')
print('%s: %s; %s' % (how, desc(got), same))
EOF
getfs() {	# out
	python3 -I -c '
import fcntl, os, sys
fd = os.open(sys.argv[1], os.O_RDONLY)
b = bytearray(256); fcntl.ioctl(fd, 0x81009431, b); b = bytes(b); n = b.index(0) if 0 in b else 256
open(sys.argv[2], "wb").write(b[:n])
print(sum(1 for c in b[n:] if c))' $w/m $1
}
look() {	# 名前 時
	cat $lp | head -c -1 > $w/p; t=$(getfs $w/g)
	note "  $1 $2 /proc $(python3 -I $w/cmp.py $w/want $w/p x | sed 's/^x: //')"
	note "  $1 $2 GETFSLABEL $(python3 -I $w/cmp.py $w/want $w/g x | sed 's/^x: //'), $t nonzero after NUL"
}
lab() {	# 名前 python の式 (書く label の byte 列) [mount option]
	python3 -I -c "import sys; sys.stdout.buffer.write($2)" > $w/want
	nm ${l}p1 $3
	cat $w/want > $lp 2> $w/e; rc=$?
	note "label $1 ($(wc -c < $w/want) bytes written${3:+, -o $3}): write rc $rc $(sed 's/.*: //' $w/e)"
	look $1 cached
	umount $w/m
	LC_ALL=C.UTF-8 ntfslabel ${l}p1 2> /dev/null | head -c -1 > $w/d
	note "  $1 ntfslabel $(python3 -I $w/cmp.py $w/want $w/d x | sed 's/^x: //')"
	nm ${l}p1 $3
	look $1 remount
	umount $w/m
}
k='"\u3042"'
lab kana-128 "($k * 128).encode()"
lab a-kana-127 "(\"a\" + $k * 127).encode()"
lab kana-85 "($k * 85).encode()"
lab a-kana-85 "(\"a\" + $k * 85).encode()"
lab kana-86 "($k * 86).encode()"
lab emoji-64 "(\"\U0001F600\" * 64).encode()"
lab ascii-128 "b\"a\" * 128"
# iocharset: 書いた byte 列と、remount 後に返る byte 列
lab latin1-e9 "b\"\\xe9\" * 3" iocharset=iso8859-1

# ntfs-3g が書いた 128 文字の label を ntfs3 で読む
python3 -I -c "import sys; sys.stdout.buffer.write(($k * 128).encode())" > $w/want
LC_ALL=C.UTF-8 ntfslabel ${l}p1 "$(cat $w/want)" 2> $w/e; note "label ntfslabel-kana-128: ntfslabel write rc $? $(cat $w/e)"
LC_ALL=C.UTF-8 ntfslabel ${l}p1 2> /dev/null | head -c -1 > $w/d
note "  ntfslabel-kana-128 ntfslabel $(python3 -I $w/cmp.py $w/want $w/d x | sed 's/^x: //')"
nm ${l}p1; look ntfslabel-kana-128 mount; umount $w/m

# Windows に見せる image。label は kernel に依らず disk 上で同じなので、印に名前を付ける
python3 -I -c "import sys; sys.stdout.buffer.write(($k * 128).encode())" > $w/want
nm ${l}p1; cat $w/want > $lp; umount $w/m
losetup -d $l
qemu-img convert -f raw -O vpc -o subformat=fixed,force_size=on $w/d.raw $w/out.vhd && gzip -1 -c $w/out.vhd > $out/$name-kana.vhd.gz
rm -f "${w:?}"/d.raw "${w:?}"/out.vhd

note "dmesg: $(dmesg | grep -E 'WARNING|BUG|KASAN|UBSAN|Oops|general protection' | head -6 | tr '\n' ';')"
dmesg | grep -i ntfs3 | sed 's/^[^]]*] //' | sort | uniq -c | sort -rn | head -12 > $out/$name-dmesg.txt
note END
