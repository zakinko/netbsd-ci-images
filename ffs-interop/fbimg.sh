#!/bin/sh
# FreeBSD で走る: 試験に使う image を img/ に作る。
set -e
cc -o links ffs-interop/links.c; cc -o filerev ffs-interop/filerev.c
mkdir -p img
kldstat -q -m ufs || true
mk() {	# name size newfs の引数: /mnt に mount したままにする
	n=$1; s=$2; shift 2
	truncate -s $s img/$n.img; m=$(mdconfig -a -t vnode -f img/$n.img)
	newfs "$@" /dev/$m > /dev/null
	mount $MO /dev/$m /mnt
}
MO=
fl() { dumpfs /dev/$m | grep -E '^flags|metaspace' | tr '\n' ' ' | sed "s/^/I $1 /"; echo; }
fin() { umount /mnt; fl $1; mdconfig -d -u $m; }
hash() { (cd $1 && find . -type f | sort | xargs sha256 -r | sha256); }

# 1. link 数
for x in "nl -O2" "nl1 -O1"; do
	set -- $x; mk $1 300m $2 -i 4096
	dd if=/dev/random of=/mnt/many bs=64k count=20 2> /dev/null; mkdir /mnt/d /mnt/D
	./links /mnt/many /mnt/d 39999; ./links -d /mnt/D 33000
	echo "I $1 $(stat -f '%N %l' /mnt/many /mnt/D | tr '\n' ' ') $(sha256 -q /mnt/many)"
	sha256 -q /mnt/many > img/$1.sum; fin $1
done
# 2. di_modrev
mk mr 64m -O2; echo one > /mnt/a; mkdir /mnt/d; echo x > /mnt/d/x
echo "I mr filerev $(./filerev /mnt/a /mnt/d)"; fin mr
# 3. 64bit の quota
kldload -n ufs 2> /dev/null || true
mk qt 64m -O2; echo hello > /mnt/f; chown 1001 /mnt/f; umount /mnt
echo "/dev/$m /mnt ufs rw,userquota,groupquota 0 0" > fst; cp /etc/fstab /etc/fstab.o; cat fst >> /etc/fstab
mount /mnt; quotacheck -c 64 /mnt > /dev/null 2>&1 || quotacheck -v /mnt || true
quotaon /mnt || echo "I qt quotaon failed"
edquota -u -e /mnt:100:200:10:20 1001 || echo "I qt edquota failed"
quota -v -u 1001 | tail -1 | sed 's/^/I qt quota /'; quotaoff /mnt || true
ls -l /mnt/quota.* | sed 's/^/I qt /'; hexdump -C /mnt/quota.user | head -3 | sed 's/^/I qt /'
sha256 -q /mnt/quota.user > img/qt.sum; fin qt; cp /etc/fstab.o /etc/fstab
# 4. ACL と拡張属性
mk pa 64m -O2; umount /mnt; tunefs -a enable /dev/$m > /dev/null 2>&1; mount /dev/$m /mnt
mkdir /mnt/d; for f in ro rw no; do echo secret > /mnt/d/$f; chmod 600 /mnt/d/$f; done
setfacl -m u:1001:r-- /mnt/d/ro; setfacl -m u:1001:rw- /mnt/d/rw
mkdir /mnt/inh; setfacl -d -m u::rwx,g::r-x,o::---,m::rwx,u:1001:rwx /mnt/inh
setextattr user color blue /mnt/d/rw
getfacl /mnt/d/ro /mnt/inh | sed 's/^/I pa /'; fin pa
mk na 64m -O2; umount /mnt; tunefs -N enable /dev/$m > /dev/null 2>&1; mount /dev/$m /mnt
mkdir /mnt/d; for f in ro rw no; do echo secret > /mnt/d/$f; chmod 600 /mnt/d/$f; done
echo open > /mnt/d/deny; chmod 644 /mnt/d/deny
setfacl -a 0 u:1001:r::allow /mnt/d/ro; setfacl -a 0 u:1001:rw-p::allow /mnt/d/rw
setfacl -a 0 u:1001:r::deny /mnt/d/deny
mkdir /mnt/inh; setfacl -a 0 u:1001:rwx:fd:allow /mnt/inh
setextattr user color blue /mnt/d/rw
getfacl /mnt/d/ro /mnt/d/deny /mnt/inh | sed 's/^/I na /'; fin na
# ACL を使わない素の UFS2 と、拡張属性
mk ea 64m -O2; echo a > /mnt/a; setextattr user color blue /mnt/a; fin ea
# 5. TRIM
mk tr 128m -O2 -t; dd if=/dev/random of=/mnt/big bs=1m count=60 2> /dev/null; echo keep > /mnt/keep; fin tr
# 6. FS_UNCLEAN: clean でない fs を mount -f し、mount 中に写す。un2 は外した後
mk un0 64m -O2; cp -R /etc /mnt/seed; sync; cp img/un0.img img/un.img; umount /mnt; mdconfig -d -u $m; rm img/un0.img
m=$(mdconfig -a -t vnode -f img/un.img); mount -f /dev/$m /mnt; echo a > /mnt/after; sync; cp img/un.img img/un2.img
umount /mnt; fl un; mdconfig -d -u $m
m=$(mdconfig -a -t vnode -f img/un2.img); fl un2; mdconfig -d -u $m
# 7. SU だけ、何も無し、UFS1。9. SU+J
mk su2 96m -O2 -U; cp -R /etc /mnt/seed; fin su2
mk su1 96m -O1 -U; cp -R /etc /mnt/seed; fin su1
mk pl2 96m -O2; cp -R /etc /mnt/seed; fin pl2
mk pl1 96m -O1; cp -R /etc /mnt/seed; fin pl1
mk nd 128m -O2 -U -j; cp -R /etc /mnt/seed; fin nd
# 8. cylinder group の小さい fs と、大きい log
# (cg の半分の sector 数が 1MB を少し超える組と、それに足りない lx)
for x in "ld 2g -c 4608" "lt 256m -c 4608" "le 256m -c 4608 -s 131072" "lx 256m -c 512"; do
	set -- $x; n=$1; s=$2; shift 2
	mk $n $s -O2 "$@"; cp -R /etc /mnt/seed
	dumpfs /dev/$m | grep -E 'fpg|^ncg' | head -2 | sed "s/^/I $n /"; fin $n
done
# 11. FreeBSD の snapshot (sn: 素の UFS2、sj: SU+J では作れなければ飛ばす)
for x in "sn -O2" "s1 -O1" "su -O2 -U"; do
	set -- $x; n=$1; shift
	mk $n 128m "$@"; mkdir /mnt/seed; cp -R /etc /usr/share/man/man4 /mnt/seed/; echo old > /mnt/seed/x
	mksnap_ffs /mnt/.snap/s1 2>&1 || { mkdir -p /mnt/.snap; mksnap_ffs /mnt /mnt/.snap/s1; }
	echo new > /mnt/seed/x
	sn=$(mdconfig -a -t vnode -o readonly -f /mnt/.snap/s1); mkdir -p /s; mount -o ro /dev/$sn /s
	hash /s/seed > img/$n.sum; echo "I $n snapshot x=$(cat /s/seed/x) $(cat img/$n.sum)"; umount /s; mdconfig -d -u $sn
	fin $n
done
ls -ls img | sed 's/^/I /'
gzip -1 img/*.img
