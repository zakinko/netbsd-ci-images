#!/bin/sh
# FreeBSD: import the pool the OmniOS job wrote (rd-* carry the bits on
# disk), look at it through FreeBSD's acl layer, and serve it with
# Samba's vfs_zfsacl.
set -x
PW=Sb-3cr3t9x
D=/var/tmp/sb; O=$D/out
mkdir -p $O; cp smb-nfs-bits/findace.c smb-nfs-bits/zdbscan-ozfs.sh $D/
gunzip -c pool/pool.vdev.gz > $D/vdev || exit 1
cd $D; cc -Wall -o findace findace.c || exit 1
uname -a; freebsd-version -ku; zfs version
zpool import -f -d $D t || exit 1
zpool get -H version t; zfs get -H aclmode,aclinherit,version,xattr t/fs
ls -lin /t/fs
for f in /t/fs/rd-*; do getfacl -n $f; done
pw useradd smbu -u 2001; pw useradd smbv -u 2002
SAMBA=$(pkg search -q '^samba4[0-9]*-' | sort -V | tail -1)
echo "pkg $SAMBA"; pkg install -y $SAMBA > /dev/null || exit 1
smbd -V; smbd -b | grep -E 'CONFIGFILE|MODULESDIR'
ls $(smbd -b | awk '/MODULESDIR/ {print $2}')/vfs | grep -E 'zfsacl|nfs4'
CONF=$(smbd -b | awk '/CONFIGFILE/ {print $2}')
cat > $CONF <<EOC
[global]
	server role = standalone server
	disable netbios = yes
	smb ports = 445
	map to guest = never
	log level = 1 acls:10 vfs:10
	log file = $O/samba.log
[t]
	path = /t/fs
	read only = no
	vfs objects = zfsacl
	nfs4:mode = simple
	nfs4:acedup = merge
EOC
for u in smbu smbv; do printf '%s\n%s\n' "$PW" "$PW" | smbpasswd -s -a $u; done
smbd -D -s $CONF; sleep 5
pgrep -l smbd; sockstat -4l | grep ':445'
