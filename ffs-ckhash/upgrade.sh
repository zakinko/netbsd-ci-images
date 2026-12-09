#!/bin/sh
# Runs inside the guest as root: move it to one NetBSD-daily snapshot.
#   upgrade.sh <snap> kernel    kernel and modules only; reboot after
#   upgrade.sh <snap> userland  base, comp and tests, once the new
#                               kernel is running
# The userland goes in second: a -current sshd and shutdown under the
# old kernel stop answering, which is how the first try hung.
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
SNAP=$1
B=https://nycdn.netbsd.org/pub/NetBSD-daily/HEAD/$SNAP/$(uname -m)/binary/sets
# amd64 has its sets as .tar.xz, i386 and hppa as .tgz.  Sets the host
# has put in /root/sets already are not fetched again.
mkdir -p /root/sets && cd /root/sets || exit 1
have() { [ -f $1.tar.xz ] && echo $1.tar.xz && return; [ -f $1.tgz ] && echo $1.tgz; }
get() { for s in "$@"; do n=0; until [ -n "$(have $s)" ] || ftp -4 -V -o $s.tar.xz $B/$s.tar.xz || { rm -f $s.tar.xz; ftp -4 -V -o $s.tgz $B/$s.tgz; }; do rm -f $s.tar.xz $s.tgz; n=$((n+1)); [ $n -ge 5 ] && { echo "cannot fetch $s"; exit 1; }; sleep 20; done; done; }
x() { f=$(have $1); case $f in *.tgz) tar -C $2 -xzpf $f ;; *) tar -C $2 -xJpf $f ;; esac; }
case $2 in
kernel)
	get kern-GENERIC modules
	x modules / || exit 1
	x kern-GENERIC /root/sets && cp /netbsd /netbsd.old && cp /root/sets/netbsd /netbsd || exit 1
	;;
userland)
	get base comp tests
	for s in base comp tests; do x $s / || exit 1; rm -f $(have $s); done
	# New connections after this run the new sshd with the old
	# /etc/ssh/sshd_config; show whether it accepts it while this
	# session is still open.
	/usr/sbin/sshd -V 2>&1 | head -1
	/usr/sbin/sshd -t; echo "sshd -t rc=$?"
	grep -vE '^#|^$' /etc/ssh/sshd_config
	ls /etc/ssh
	;;
*)	exit 2 ;;
esac
df -h /
