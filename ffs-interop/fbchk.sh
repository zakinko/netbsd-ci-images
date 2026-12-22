#!/bin/sh
# FreeBSD で走る: NetBSD から戻った image を調べる。 fbchk.sh <run|kill> <image.gz>...
M=$1; shift
[ -x filerev ] || { cc -o filerev ffs-interop/filerev.c; cc -o sbf wapbl-fbsd/sbf.c; }
mkdir -p /s st
hash() { (cd $1 && find . -type f | sort | xargs sha256 -r | sha256); }
ck() { r=0; fsck_ffs -n -f /dev/$m > n.txt 2>&1 || r=$?; echo "F $b fsck -fn exit $r $(grep -vE '^\*\*|files,|^$' n.txt | head -4 | tr '\n' ';')"; }
as() { r=0; chroot -u 1001 / /bin/sh -c "$1" > n.txt 2>&1 || r=$?; echo "F $b uid1001 '$1' exit $r $(head -1 n.txt)"; }
for z in "$@"; do
	[ -f $z ] || continue
	b=$(basename $z .img.gz); n=${b##*-}; v=${b%%-*}
	gunzip -c $z | dd of=w.img bs=1m conv=sparse 2> /dev/null; m=$(mdconfig -a -t vnode -f w.img)
	echo "F == $b $(./sbf w.img | grep -E '^(flags|clean|metaspace)' | tr '\n' ' ')"
	if [ $M = kill ]; then
		case $n in nd) ;; *) r=0; fsck_ffs -p /dev/$m > n.txt 2>&1 || r=$?; echo "F $b fsck -p exit $r $(head -4 n.txt | tr '\n' ';')" ;; esac
		r=0; fsck_ffs -y /dev/$m > n.txt 2>&1 || r=$?; echo "F $b fsck -y exit $r $(grep -vE '^\*\*|files,|^$' n.txt | head -4 | tr '\n' ';')"
		if [ $n = nd ]; then
			tunefs -n disable /dev/$m 2>&1 | tail -1 | sed "s/^/F $b tunefs | /"
			echo "F $b $(./sbf w.img | grep -E '^(flags|clean)' | tr '\n' ' ')"
			mdconfig -d -u $m; cp w.img st/$v-ndb.img; gzip -1 st/$v-ndb.img; continue
		fi
	fi
	ck
	if ! mount /dev/$m /mnt 2> m.txt; then echo "F $b mount FAILED $(cat m.txt)"; mdconfig -d -u $m; continue; fi
	case $n in
	nl|nl1)	echo "F $b $(stat -f '%N %l' /mnt/many /mnt/D | tr '\n' ' ') $([ "$(sha256 -q /mnt/many)" = "$(cat img/$n.sum)" ] && echo same || echo DIFFERENT)" ;;
	mr)	echo "F $b filerev $(./filerev /mnt/a /mnt/d) $(cat /mnt/a | tr '\n' ' ')" ;;
	qt)	echo "F $b quota.user $([ "$(sha256 -q /mnt/quota.user)" = "$(cat img/qt.sum)" ] && echo same || echo DIFFERENT)" ;;
	pa|na)	for f in d/ro d/rw d/nb inh inh/f inh/sub; do getfacl /mnt/$f 2>&1 | sed "s/^/F $b | /"; done
		getextattr -q user nb /mnt/d/rw 2>&1 | sed "s/^/F $b nb=/"; echo; as "cat /mnt/d/nb"; as "cat /mnt/inh/f"; as "echo w >> /mnt/d/ro" ;;
	ea)	getextattr -q user nb /mnt/a 2>&1 | sed "s/^/F $b nb=/"; echo; getextattr -q user color /mnt/a 2>&1 | sed "s/^/F $b color=/"; echo ;;
	sn|s1|su|snl)
		sn=$(mdconfig -a -t vnode -o readonly -f /mnt/.snap/s1)
		r=0; fsck_ffs -n -f /dev/$sn > n.txt 2>&1 || r=$?; echo "F $b snapshot fsck -fn exit $r $(grep -vE '^\*\*|files,|^$' n.txt | head -4 | tr '\n' ';')"
		if mount -o ro /dev/$sn /s 2> m.txt; then
			o=$n; [ $n = snl ] && o=sn
			echo "F $b snapshot x=$(cat /s/seed/x) $([ "$(hash /s/seed 2> /dev/null)" = "$(cat img/$o.sum)" ] && echo same || echo DIFFERENT)"; umount /s
		else echo "F $b snapshot mount FAILED $(cat m.txt)"; fi
		mdconfig -d -u $sn
		echo fb > /mnt/fb; rm -rf /mnt/nb; r=0; rm -f /mnt/.snap/s1 || r=$?; echo "F $b rm snapshot exit $r" ;;
	*)	ls /mnt/nb 2> /dev/null | wc -l | sed "s/^/F $b nb/" ;;
	esac
	echo fb > /mnt/fbwrote; umount /mnt; ck
	echo "F $b after $(./sbf w.img | grep -E '^(flags|clean|metaspace)' | tr '\n' ' ')"
	mdconfig -d -u $m
done
rm -f w.img
