#!/bin/sh
# OmniOS: pool, local acl(2), then the kernel SMB server and NFS server
# on the same dataset for the Linux clients on the runner.
set -x
PW=Sb-3cr3t9x
D=/var/tmp/sb; O=$D/out
mkdir -p $O; cp smb-nfs-bits/*.c smb-nfs-bits/*.py smb-nfs-bits/zdbscan.sh $D/; cd $D
gcc -Wall -o om_ace om_ace.c && gcc -Wall -o findace findace.c || exit 1
uname -a; cat /etc/release; pkg list -H entire system/file-system/zfs service/file-system/smb service/file-system/nfs
MASKS="0 0x00200000 0x00400000 0x00800000 0x00E00000 0x01000000"
mkfile 256m $D/vdev
# -d: no feature flags, so that FreeBSD's OpenZFS imports the pool later.
zpool create -d -O aclmode=passthrough -O aclinherit=passthrough \
    -O mountpoint=/t t $D/vdev || exit 1
zfs create -o casesensitivity=mixed -o nbmand=on t/fs
zfs get -H aclmode,aclinherit,version,xattr,casesensitivity t/fs
zpool get -H version t

# 1. local acl(2)
for m in $MASKS; do
	f=/t/fs/loc-$m; touch $f
	./om_ace set $f $m
	./om_ace get $f
	ls -V $f
done
# chmod(1) A+ takes names only; record what it says about a number.
touch /t/fs/chmodA
chmod A+everyone@:0x00800000:allow /t/fs/chmodA; echo "chmod rc $?"
chmod A+everyone@:read_data/read_attributes/read_acl/synchronize:allow /t/fs/chmodA; echo "chmod rc $?"
ls -V /t/fs/chmodA

# 2. users for SMB.  pam_smb_passwd keeps /var/smb/smbpasswd in step.
useradd -u 2001 smbu; useradd -u 2002 smbv
if [ -f /etc/pam.d/other ]; then
	grep -q pam_smb_passwd /etc/pam.d/other ||
	    echo 'password required pam_smb_passwd.so.1 nowarn' >> /etc/pam.d/other
	cat /etc/pam.d/other
else
	echo 'other password required pam_smb_passwd.so.1 nowarn' >> /etc/pam.conf
fi
svcadm enable -r smb/server; sleep 5
python3 pw.py smbu "$PW"; python3 pw.py smbv "$PW"
ls -l /var/smb; cut -d: -f1,2 /var/smb/smbpasswd
zfs set sharesmb=name=t t/fs
zfs set sharenfs='rw,anon=0' t/fs
svcadm enable -r nfs/server; sleep 5
sharectl get nfs | grep -E 'server_versmax|server_versmin'
sharemgr show -vp; svcs -x; svcs smb/server nfs/server

# 3. files the clients write to, owned by smbu (SMB needs WRITE_DAC)
for m in $MASKS; do
	touch /t/fs/smb-$m /t/fs/samba-$m; chown smbu /t/fs/smb-$m /t/fs/samba-$m
done
# 4. files the clients read: the bit put on disk with acl(2)
for m in $MASKS; do
	f=/t/fs/rd-$m; touch $f; chown smbu $f; ./om_ace set $f $m
done
ls -li /t/fs
