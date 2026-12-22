#!/bin/sh
# FreeBSD で走る: fbsuj.sh crash|clean <image.gz>...
# crash: NetBSD が落とした image を FreeBSD の fsck_ffs -p だけで直せるか、その後の
#   mount が soft updates と journaling を使うか、tunefs -n enable で戻るか。
#   直した image を st/<ver>-fb-<名前>.img に残す。
# clean: NetBSD が外した (か直した) image の flags と mount。
W=$1; shift
# dumpfs は soft updates が無いと FS_SUJ を出さない (15.0)。生の値も出す
fl() { f=$(sync; ./sbf /dev/$m | grep '^flags' | cut -d' ' -f2); echo "$f$(dumpfs /dev/$m | grep -E '^flags' | cut -f2- | sed 's/^/ /')"; }
at() { m=$(mdconfig -a -t vnode -f $1); }
dt() { mdconfig -d -u $m; }
fsckfn() {
	r=0; fsck_ffs -f -n /dev/$m > n.txt 2>&1 || r=$?
	echo "$1 fsck -fn exit $r, $(grep -cE 'INCORRECT|BAD|MISSING|UNREF|UNALLOC|WRONG|DUP|ZERO|PARTIALLY|LINK COUNT|CHECK.HASH' n.txt) complaints $(grep -vE '^\*\*|files,|^$|DIRECTORY DEPTH' n.txt | head -4 | tr '\n' ';')"
}
mrw() {	# label
	if mount /dev/$m /mnt 2> e.txt; then
		echo "$1 rw mount: $(mount | grep ' /mnt ') files $(ls /mnt/nb /mnt/seed 2>/dev/null | wc -l)"
		mkdir /mnt/fb$$; cp -R /etc /mnt/fb$$/; umount /mnt; echo "$1 after umount flags: $(fl)"
	else echo "$1 rw mount REFUSED: $(head -1 e.txt)"; fi
}
suj() {	# fsck の出力から: journal を使ったか
	grep -E 'SU\+J|[Jj]ournal|journal' $1 | head -6 | tr '\n' ';'
}
mkdir -p st
for z in "$@"; do
	b=$(basename $z .img.gz); L="C $b"
	gunzip -c $z > w.img; at w.img
	echo "$L flags: $(fl) $(./sbf w.img | grep '^clean')"
	if [ $W = clean ]; then
		fsckfn "$L"; mrw "$L"; fsckfn "$L again"; dt; continue
	fi
	r=0; mount /dev/$m /mnt 2> e.txt || r=$?; [ $r = 0 ] && umount /mnt
	echo "$L mount before fsck exit $r $(head -1 e.txt)"
	tunefs -n enable /dev/$m 2>&1 | tail -1 | sed "s/^/$L tunefs before fsck: /"
	r=0; fsck_ffs -F -p /dev/$m > n.txt 2>&1 || r=$?; echo "$L fsck -F -p exit $r"
	r=0; fsck_ffs -p /dev/$m > n.txt 2>&1 || r=$?
	grep -vE '^$' n.txt | head -5 | sed "s/^/$L -p | /"; tail -3 n.txt | sed "s/^/$L -p ... | /"
	echo "$L fsck -p exit $r ($(wc -l < n.txt | tr -d ' ') lines) journal: $(suj n.txt)"
	echo "$L flags after -p: $(fl)"
	if [ $r != 0 ]; then
		r=0; fsck_ffs -y /dev/$m > n.txt 2>&1 || r=$?; echo "$L fsck -y exit $r $(grep -iE 'rerun|MARKED' n.txt | tr '\n' ';')"; r=0; fsck_ffs -y /dev/$m > n.txt 2>&1 || r=$?; echo "$L second fsck -y exit $r $(grep -vE '^\*\*|files,|^$' n.txt | head -3 | tr '\n' ';')"; echo "$L flags after -y: $(fl)"
	fi
	fsckfn "$L"
	cp w.img st/${b%%-*}-fb-${b##*-}.img
	mrw "$L"
	tunefs -n enable /dev/$m 2>&1 | tail -1 | sed "s/^/$L tunefs -n enable: /"
	mrw "$L tuned"; fsckfn "$L tuned"; dt
	# 二つ目の守り: FS_NEEDSFSCK を落とし FS_DOSOFTDEP を立てても、fs_mtime が
	# 違うので FreeBSD は古い journal を使わない
	gunzip -c $z > w.img; at w.img
	if [ $(( $(./sbf w.img | awk '/^flags/{print $2}') & 8 )) = 8 ] && ./sbf w.img | grep -q '^clean 0'; then
		./sbset /dev/$m 0x4 0x2 | sed "s/^/$L bare: /"
		r=0; fsck_ffs -p /dev/$m > n.txt 2>&1 || r=$?; echo "$L bare fsck -p exit $r journal: $(suj n.txt)"
	fi
	dt
done
rm -f w.img n.txt e.txt
if [ $W = crash ]; then
	# FS_SUJ だけで soft updates の無い fs を FreeBSD 自身が使い、落ちたとき
	gunzip -c img/off.img.gz > o.img; at o.img; mount /dev/$m /mnt
	i=0; while [ $i -lt 1000 ]; do mkdir -p /mnt/seed/o$i; echo $i > /mnt/seed/o$i/f; i=$((i + 1)); done
	echo "O mounted: $(mount | grep ' /mnt ')"; tunefs -p /dev/$m 2>&1 | grep -E 'soft update' | sed 's/^/O /'
	cp o.img oc.img; umount /mnt; echo "O after umount flags: $(fl)"
	tunefs -j enable /dev/$m 2>&1 | sed 's/^/O tunefs -j enable: /'; echo "O flags: $(fl)"; dt
	at oc.img; echo "O crashed flags: $(fl) $(./sbf oc.img | grep '^clean')"
	r=0; mount /dev/$m /mnt 2> e.txt || r=$?; [ $r = 0 ] && umount /mnt; echo "O crashed mount exit $r $(head -1 e.txt)"
	r=0; fsck_ffs -p /dev/$m > n.txt 2>&1 || r=$?; head -8 n.txt | sed 's/^/O crashed -p | /'
	echo "O crashed fsck -p exit $r"; echo "O flags: $(fl)"; fsckfn "O"; dt; rm -f o.img oc.img
	gzip -1 st/*.img
fi
