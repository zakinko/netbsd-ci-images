#!/bin/sh
# ntfs3 の残り: 長い label、nocase の stream 名、FS_IOC_GETFSLABEL の尻尾、directory への symlink。
#   ntfs3-rest-guest.sh <in> <out> <label>
in=$1 out=$2 label=$3
w=/run/w
mkdir -p $out $w && mount -t tmpfs -o size=2g none $w && mkdir $w/m
sum=$out/$label.txt; : > $sum
note() { printf '%s\n' "$*" | tee -a $sum; }
note "# $label kernel $(uname -r) $(uname -v)"
dmesg -C
nm() {
	mount -i -t ntfs3 ${2:+-o $2} $1 $w/m 2> $w/mnt.err && [ "$(awk -v m=$w/m '$2 == m { print $3 }' /proc/mounts | tail -1)" = ntfs3 ]
}
must() { nm "$@" || { note "!! mount of $1 ($2) failed: $(cat $w/mnt.err)"; exit 1; }; }
mk() {
	truncate -s $2 $w/$1.raw; echo 'type=7' | sfdisk -q $w/$1.raw
	l=$(losetup -f -P --show $w/$1.raw); mkntfs -Q -q -L T ${l}p1 > /dev/null 2>&1
}
rep() { printf '%0'$2'd' 0 | sed "s/0/$1/g"; }

# --- 1. 長い label。書いた結果、remount 後に kernel が返すもの、ntfs-3g が disk から読む長さ
mk lab 64M
must ${l}p1
lp=/proc/fs/ntfs3/$(basename ${l}p1)/label
lab() {	# 名前 label
	printf '%s' "$2" > $lp 2> $w/e; rc=$?
	umount $w/m; d=$(ntfslabel ${l}p1 2> /dev/null); must ${l}p1
	r=$(cat $lp)
	note "label $1: write rc $rc ($(sed 's/.*: //' $w/e)); remount chars $(printf '%s' "$r" | wc -m); ntfslabel chars $(printf '%s' "$d" | wc -m); same as written: $([ "$r" = "$2" ] && echo yes || echo no)"
}
printf 'before' > $lp
lab ascii-128 "$(rep a 128)"
lab ascii-129 "$(rep b 129)"
lab ascii-255 "$(rep c 255)"
lab ascii-256 "$(rep d 256)"
lab ascii-300 "$(rep e 300)"
lab ascii-384 "$(rep f 384)"
lab kana-128 "$(rep あ 128)"
lab kana-300 "$(rep い 300)"
lab colon-300 "x:$(rep g 298)"
python3 -I -c '
import fcntl, os, sys
fd = os.open(sys.argv[1], os.O_RDONLY)
for n in (128, 129, 256):
    try:
        fcntl.ioctl(fd, 0x41009432, (b"h" * n).ljust(256, b"\0")[:256]); r = "ok"
    except OSError as e:
        r = e.strerror
    b = bytearray(256); fcntl.ioctl(fd, 0x81009431, b)
    print("label ioctl-%d: FS_IOC_SETFSLABEL %s; GETFSLABEL length %d" % (n, r, bytes(b).index(0) if 0 in b else 256))' $w/m > $w/io 2>&1
while read -r x; do note "$x"; done < $w/io

# --- 3. FS_IOC_GETFSLABEL の 256 byte の、最初の NUL より後ろ
python3 -I -c '
import fcntl, os, sys
fd = os.open(sys.argv[1], os.O_RDONLY)
lp = sys.argv[2]
def get():
    b = bytearray(256); fcntl.ioctl(fd, 0x81009431, b); b = bytes(b)
    n = b.index(0)
    return "%r, %d nonzero bytes after the NUL %r" % (b[:n], sum(1 for c in b[n:] if c), b[n:].rstrip(b"\0")[:40])
fcntl.ioctl(fd, 0x41009432, b"LONGLABEL_0123456789".ljust(256, b"\0"))
fcntl.ioctl(fd, 0x41009432, b"ab".ljust(256, b"\0"))
print("getfslabel after ioctl LONGLABEL_0123456789 then ab: " + get())
open(lp, "w").write("PROCLABEL_ABCDEFGHIJ")
open(lp, "w").write("cd")
print("getfslabel after proc PROCLABEL_ABCDEFGHIJ then cd: " + get())' $w/m $lp > $w/io 2>&1
while read -r x; do note "$x"; done < $w/io
umount $w/m; must ${l}p1
python3 -I -c '
import fcntl, os, sys
fd = os.open(sys.argv[1], os.O_RDONLY)
b = bytearray(256); fcntl.ioctl(fd, 0x81009431, b); b = bytes(b); n = b.index(0)
print("getfslabel after remount: %r, %d nonzero bytes after the NUL" % (b[:n], sum(1 for c in b[n:] if c)))' $w/m > $w/io 2>&1
while read -r x; do note "$x"; done < $w/io
umount $w/m; losetup -d $l; rm -f "${w:?}"/lab.raw

# --- 2. nocase で、非 ASCII の stream 名が別々の stream になるか
mk nc 64M
for cfg in default nocase; do
	o=$cfg; [ $cfg = default ] && o=
	must ${l}p1 $o; cd $w/m
	f=g_$cfg
	echo main > $f
	(printf 'E1' > "$f:é") 2> $w/e; r1=$?
	(printf 'E2' > "$f:è") 2>> $w/e; r2=$?
	(printf 'A1' > "$f:a") 2>> $w/e; r3=$?
	(printf 'A2' > "$f:b") 2>> $w/e; r4=$?
	note "streams $cfg: write rc $r1 $r2 $r3 $r4; $f:é='$(cat "$f:é" 2>&1)' $f:è='$(cat "$f:è" 2>&1)' $f:É='$(cat "$f:É" 2>&1 | sed 's/.*: //')' $f:a='$(cat "$f:a" 2>&1)' $f:A='$(cat "$f:A" 2>&1 | sed 's/.*: //')' $f:b='$(cat "$f:b" 2>&1)'; query_streams: $(cat "$f:query_streams" 2>&1 | sort | tr '\n' ' ')"
	(printf 'Z1' > "日本:ü") 2> /dev/null; (printf 'Z2' > "日本:ö") 2> /dev/null
	note "streams $cfg non-ASCII base: 日本:ü='$(cat '日本:ü' 2>&1)' 日本:ö='$(cat '日本:ö' 2>&1)'; query_streams: $(cat '日本:query_streams' 2>&1 | sort | tr '\n' ' ')"
	ls > /dev/null; cd /; umount $w/m; must ${l}p1 $o; cd $w/m
	note "streams $cfg after remount: $f:é='$(cat "$f:é" 2>&1)' $f:è='$(cat "$f:è" 2>&1)' $f:É='$(cat "$f:É" 2>&1 | sed 's/.*: //')'; query_streams: $(cat "$f:query_streams" 2>&1 | sort | tr '\n' ' ')"
	note "names $cfg: É.txt and é.txt: $(echo 1 > é.txt; cat É.txt 2>&1 | sed 's/.*: //')"
	cd /; umount $w/m
done
ntfsinfo -F 'g_nocase' ${l}p1 2> /dev/null | grep -E 'Attribute name|Type:' | grep -A0 -i name | sort | uniq -c | sed 's/^/  /' > $w/io
note "on disk g_nocase named attributes: $(grep -c . $w/io)"; while read -r x; do note "  $x"; done < $w/io
losetup -d $l; rm -f "${w:?}"/nc.raw

# --- 4. directory への symlink。Windows が作ったものと ntfs3 が作ったものの印を並べる
dump() {	# dev path name
	ntfsinfo -v -F "$2" $1 > $out/$label-rec-$3.txt 2>&1
	note "record $3: $(grep -iE 'flag|^Dumping attribute|attributes|Reparse Tag|Index' $out/$label-rec-$3.txt | tr -s ' \t' ' ' | tr '\n' ';')"
}
cp --sparse=always $in/win-ntfs.vhd $w/win.vhd
lw=$(losetup -f -P --show $w/win.vhd)
for p in ${lw}p1 ${lw}p2; do [ -b $p ] && [ "$(blkid -o value -s TYPE $p)" = ntfs ] && part=$p; done
for r in junction sym_dir sym_file sym_rel target_dir; do dump $part src/$r win-$r; done
nm $part ro && { for r in junction sym_dir sym_file; do note "win $r on ntfs3: stat $(stat -c '%F' $w/m/src/$r) -> $(stat -L -c '%F' $w/m/src/$r 2>&1 | sed 's/.*: //')"; done; umount $w/m; }
losetup -d $lw; rm -f "${w:?}"/win.vhd
mk ls 64M
must ${l}p1; mkdir $w/m/d; echo x > $w/m/f
ln -s d $w/m/sym_d; ln -s f $w/m/sym_f; ln -s nothere $w/m/sym_none
for r in sym_d sym_f sym_none; do note "ntfs3 $r: stat $(stat -c '%F' $w/m/$r) -> $(stat -L -c '%F' $w/m/$r 2>&1 | sed 's/.*: //')"; done
umount $w/m
for r in sym_d sym_f d; do dump ${l}p1 $r ntfs3-$r; done
losetup -d $l; rm -f "${w:?}"/ls.raw

note "dmesg: $(dmesg | grep -E 'WARNING|BUG|KASAN|UBSAN|Oops|general protection' | head -6 | tr '\n' ';')"
dmesg | grep -i ntfs3 | sed 's/^[^]]*] //' | sort | uniq -c | sort -rn | head -12 > $out/$label-dmesg.txt
note END
