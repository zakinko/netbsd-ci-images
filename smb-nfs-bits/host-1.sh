#!/bin/sh
# Linux clients on the runner: NFSv4 (system.nfs4_acl, raw XDR) and SMB
# (smbcacls, the Samba client) against the OmniOS VM, through an ssh
# tunnel.  $1 is the share's SMB server name in the logs: smbsrv | samba.
set -x
PW=Sb-3cr3t9x
srv=$1
MASKS="0 0x00200000 0x00400000 0x00800000 0x00E00000 0x01000000"
gcc -Wall -o lx_ace smb-nfs-bits/lx_ace.c || exit 1
pgrep -f 'ssh -f -N .*omnios' > /dev/null ||
    ssh -f -N -o ExitOnForwardFailure=yes -L 2049:127.0.0.1:2049 -L 445:127.0.0.1:445 omnios || exit 1
U="smbu%$PW"
if [ $srv = smbsrv ]; then
	sudo mkdir -p /mnt/n
	sudo tcpdump -i lo -s 0 -w $PWD/nfs.pcap tcp port 2049 > /dev/null 2>&1 &
	sleep 2
	sudo mount -t nfs4 -o vers=4.1,proto=tcp 127.0.0.1:/t/fs /mnt/n ||
	    sudo mount -t nfs4 -o vers=4.0,proto=tcp 127.0.0.1:/t/fs /mnt/n || exit 1
	grep /mnt/n /proc/mounts
	for m in $MASKS; do
		f=/mnt/n/nfs-$m; sudo touch $f
		sudo ./lx_ace nfs set $f $m
		sudo ./lx_ace nfs get $f
	done
	echo "== NFS read of rd-*"
	for m in $MASKS; do sudo ./lx_ace nfs get /mnt/n/rd-$m; done
	sudo umount /mnt/n
	sleep 2; sudo pkill -x tcpdump; sleep 1
	sudo tshark -r $PWD/nfs.pcap -O nfs -V > nfs-decode.txt 2>&1
	grep -n -E 'Opcode: SETATTR|Status: NFS4|acemask|Access mask:? ?0x|access_mask' nfs-decode.txt | head -300
fi
smbclient -V
for m in $MASKS; do
	f=$srv-$m; [ $srv = smbsrv ] && f=smb-$m
	mask=$(printf 0x%08x $((0x00120081 | m)))
	smbcacls //127.0.0.1/t $f -U "$U" --numeric -a "ACL:S-1-1-0:ALLOWED/0x0/$mask"
	echo "smbcacls add $f $mask rc $?"
	smbcacls //127.0.0.1/t $f -U "$U" --numeric
done
echo "== SMB read of rd-*"
for m in $MASKS; do smbcacls //127.0.0.1/t rd-$m -U "$U" --numeric; done
echo "== SACL open as smbv (not owner, no privilege)"
python3 smb-nfs-bits/sacl.py 127.0.0.1 t smbv "$PW" rd-0 rd-0x00800000 rd-0x01000000
echo "== SACL open as smbu (owner, no privilege)"
python3 smb-nfs-bits/sacl.py 127.0.0.1 t smbu "$PW" rd-0 rd-0x01000000
