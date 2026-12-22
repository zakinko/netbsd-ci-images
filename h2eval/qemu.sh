#!/bin/bash
# Run one job in a guest: qemu.sh ENVDIR SHARE TIMEOUT [qemu args...]
# SHARE/job.sh is the job.  Leaves job.log, job.rc, console.log there and
# says what the kernel complained of.
e=$(realpath $1); s=$(realpath $2); t=$3; shift 3
rm -f "${s:?}/job.rc"
timeout -s KILL $t qemu-system-x86_64 -enable-kvm -cpu host -m ${H2_MEM:-6144} -smp ${H2_CPUS:-4} \
	-kernel $e/bzImage -append "root=/dev/vda rw init=/h2init console=ttyS0 kasan_multi_shot ignore_loglevel panic=0 $H2_APPEND" \
	-drive file=$e/root.ext4,format=raw,if=none,id=root,snapshot=on,cache=unsafe -device virtio-blk-pci,drive=root \
	-virtfs local,path=$s,mount_tag=host,security_model=none,multidevs=remap \
	-nic none -display none -monitor none -serial file:$s/console.log -no-reboot "$@"
q=$?
[ -f $s/job.rc ] || echo "!! the job did not finish (qemu $q)"
$(dirname $0)/kmsg.sh $s/console.log
exit $(cat $s/job.rc 2>/dev/null || echo 99)
