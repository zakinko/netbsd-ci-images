#!/bin/sh
# OmniOS: stop the kernel SMB server and serve the same dataset with
# Samba (vfs_zfsacl) instead.
set -x
PW=Sb-3cr3t9x
D=/var/tmp/sb; O=$D/out; cd $D
zfs set sharesmb=off t/fs
svcadm disable -s smb/server
pkg publisher
pkg install ooce/network/samba || pkg install $(pkg search -r -H -o pkg.name basename:smbd | head -1) || exit 1
pkg list -H | grep -i samba
SMBD=$(find /opt/ooce -name smbd -type f | grep /sbin/ | head -1)
BIN=$(dirname $(find /opt/ooce -name smbpasswd -type f | head -1))
$SMBD -V; $SMBD -b | grep -E 'CONFIGFILE|MODULESDIR|LOCKDIR'
find /opt/ooce -name 'zfsacl.so' -o -name 'nfs4acl_xattr.so' | head
CONF=$($SMBD -b | awk '/CONFIGFILE/ {print $2}')
mkdir -p $(dirname $CONF)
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
cat $CONF
for u in smbu smbv; do printf '%s\n%s\n' "$PW" "$PW" | $BIN/smbpasswd -s -a $u; done
$SMBD -D -s $CONF; sleep 5
pgrep -l smbd; netstat -an -f inet | grep '\.445 '
