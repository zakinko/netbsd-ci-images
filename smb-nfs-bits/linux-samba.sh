#!/bin/sh
# Samba on the Linux runner, ACLs kept by vfs_nfs4acl_xattr in the
# NFSv4.0 XDR form (encoding = nfs, version = 40) in user.nfs4acl on an
# OpenZFS dataset.  The xattr can be written by hand, so an ACE that
# carries 0x00800000 or 0x01000000 can be put in front of Samba.
set -x
PW=Sb-3cr3t9x
MASKS="0 0x00200000 0x00400000 0x00800000 0x00E00000 0x01000000"
O=$PWD/out-linux; mkdir -p $O
gcc -Wall -o lx_ace smb-nfs-bits/lx_ace.c || exit 1
smbd -V; zfs version
ls /usr/lib/x86_64-linux-gnu/samba/vfs/ | grep -E 'nfs4|zfs'
truncate -s 256M $RUNNER_TEMP/vdev
sudo zpool create -O xattr=sa -O mountpoint=/srv/z z $RUNNER_TEMP/vdev || exit 1
sudo zfs create z/t; zfs get -H acltype,xattr z/t
sudo useradd -u 2001 smbu; sudo useradd -u 2002 smbv
for u in smbu smbv; do printf '%s\n%s\n' "$PW" "$PW" | sudo smbpasswd -s -a $u; done
for m in $MASKS; do
	sudo touch /srv/z/t/samba-$m /srv/z/t/rd-$m
	sudo chown smbu /srv/z/t/samba-$m /srv/z/t/rd-$m
	sudo LX_XATTR=user.nfs4acl ./lx_ace nfs set /srv/z/t/rd-$m $m
done
sudo tee /etc/samba/smb.conf > /dev/null <<EOC
[global]
	server role = standalone server
	disable netbios = yes
	map to guest = never
	log level = 1 acls:10 vfs:10
	log file = $O/samba.log
[t]
	path = /srv/z/t
	read only = no
	vfs objects = nfs4acl_xattr
	nfs4acl_xattr:encoding = nfs
	nfs4acl_xattr:version = 40
	nfs4acl_xattr:xattr_name = user.nfs4acl
	nfs4acl_xattr:nfs4_id_numeric = yes
	nfs4:mode = simple
	nfs4:acedup = merge
EOC
sudo systemctl restart smbd; sleep 3
for m in $MASKS; do
	f=samba-$m; mask=$(printf 0x%08x $((0x00120081 | m)))
	smbcacls //127.0.0.1/t $f -U "smbu%$PW" --numeric -a "ACL:S-1-1-0:ALLOWED/0x0/$mask"
	echo "smbcacls add $f $mask rc $?"
	smbcacls //127.0.0.1/t $f -U "smbu%$PW" --numeric
	sudo LX_XATTR=user.nfs4acl ./lx_ace nfs get /srv/z/t/$f
done
echo "== SMB read of rd-*"
for m in $MASKS; do
	sudo LX_XATTR=user.nfs4acl ./lx_ace nfs get /srv/z/t/rd-$m
	smbcacls //127.0.0.1/t rd-$m -U "smbu%$PW" --numeric
done
sh smb-nfs-bits/sacl.sh 127.0.0.1
sudo chmod -R a+r $O
