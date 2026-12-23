# A FreeBSD or NetBSD to run commands in, with the images as its disks:
#   . bsdvm.sh; vm_get freebsd 15.0[-powerpc64]; vm_start [raw disk]...; vm 'command'; vm_stop
# The system is that of vmactions (anyvm-org/*-builder).  The disks are vtbd1..
# on FreeBSD and ld1.. on NetBSD.  The console goes to serial.log, socket 7000.
VD=${VD:-$HOME/vm}; mkdir -p $VD
vm_get() {
	OS=$1; REL=$2; b=https://github.com/anyvm-org/$1-builder/releases/download/v2.3.2/$1-$2
	curl -sfL $b.qcow2.zst | zstd -dq -o $VD/$1-$2.qcow2; curl -sfL -o $VD/key $b-host.id_rsa; chmod 600 $VD/key
}
vm_start() {
	set -- "$@" --; d=
	while [ "$1" != -- ]; do d="$d -drive file=$1,format=raw,if=virtio,cache=unsafe,discard=unmap"; shift; done
	img=$VD/$OS-$REL.qcow2; net=virtio-net-pci; [ $OS = netbsd ] && net=e1000
	case $REL in
	*powerpc64) q="qemu-system-ppc64 -machine pseries,accel=tcg,usb=off,cap-cfpc=broken,cap-sbbc=broken,cap-ibs=broken,cap-ccf-assist=off -cpu power9 -smp 1
		-drive file=$img,format=qcow2,if=none,id=disk0,cache=unsafe -device virtio-blk-pci,drive=disk0,bootindex=0" ;;
	*) q="qemu-system-x86_64 -machine pc,accel=kvm,smm=off -cpu host -smp 4 -drive file=$img,format=qcow2,if=virtio,cache=unsafe" ;;
	esac
	$q $d -m 6144 -chardev socket,id=s0,host=127.0.0.1,port=7000,server=on,wait=off,logfile=$VD/serial.log,logappend=on -serial chardev:s0 \
		-monitor tcp:127.0.0.1:4444,server,nowait,nodelay -rtc base=utc -display none \
		-netdev user,id=net0,net=192.168.122.0/24,host=192.168.122.1,dhcpstart=192.168.122.254,ipv6=off,hostfwd=tcp:127.0.0.1:2222-192.168.122.254:22 \
		-device $net,netdev=net0 < /dev/null > $VD/qemu.log 2>&1 &
	VMPID=$!; vm_wait
}
vm_wait() {
	n=0; until vm true 2> /dev/null; do n=$((n + 1)); [ $n -lt ${VMWAIT:-60} ] || { echo "no ssh"; tail -c 2000 $VD/serial.log $VD/qemu.log; return 1; }; sleep 5; done
}
vm() { timeout ${VMT:-600} ssh -i $VD/key -p 2222 -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR -o ConnectTimeout=5 root@127.0.0.1 "$@"; }
vm_put() { tar cf - "$@" | vm 'tar xf -'; }
vm_stop() { vm 'sync; shutdown -p now' || true; n=0; while kill -0 $VMPID 2> /dev/null && [ $n -lt 60 ]; do n=$((n + 1)); sleep 2; done; kill $VMPID 2> /dev/null || true; wait $VMPID 2> /dev/null || true; }
