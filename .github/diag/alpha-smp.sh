#!/bin/sh
# usage: alpha-smp.sh BUILDDIR NCPU BOOTS
# Boot the freshly built alpha image BOOTS times with NCPU CPUs. Each boot: wait for sshd,
# then run sshd -t in four parallel loops and count failures. Print the console when sshd never comes up.
b=$1; ncpu=$2; boots=$3
k=$(ls $b/*kernel*run* | head -1); key=$b/netbsd-11.1-alpha-host.id_rsa
# build.py leaves its verify-boot QEMU running on $b/netbsd.qcow2, so that file is a live,
# dirty disk. Stop it and boot the exported image, which is what ships.
pkill -x qemu-system-alpha && sleep 5
img=$b/netbsd-11.1-alpha.qcow2; [ -f $img ] || { zstd -dq -o $img $b/netbsd-11.1-alpha.qcow2.zst || exit 1; }
echo "kernel $k"; qemu-system-alpha --version | head -1; grep -m1 "model name" /proc/cpuinfo
SSH="ssh -q -i $key -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -p 2299 root@127.0.0.1"
n=0
for c in 1 $ncpu; do echo "== smoke boot with -smp $c"; done
while [ $n -lt $boots ]; do n=$((n+1))
  qemu-system-alpha -m 1024 -smp $ncpu -rtc base=utc,clock=host -serial file:$b/smp-$n.log -monitor none -display none \
    -netdev user,id=net0,hostfwd=tcp:127.0.0.1:2299-:22 -machine clipper,graphics=off -device e1000,netdev=net0 \
    -device mptsas1068,id=scsi0 -drive file=$img,format=qcow2,if=none,id=disk0,snapshot=on \
    -device scsi-hd,drive=disk0,bus=scsi0.0 -kernel $k -append root=/dev/sd0a & qp=$!
  i=0; up=no
  while [ $i -lt 60 ]; do i=$((i+1)); sleep 5; $SSH true 2>/dev/null && { up=yes; break; }; done
  if [ $up = yes ]; then
    r=$($SSH 't() { i=0; f=0; while [ $i -lt 150 ]; do i=$((i+1)); /usr/sbin/sshd -t 2>/dev/null || f=$((f+1)); done; echo $f; }; t & t & t & t & wait' 2>&1 | tr '\n' ' ')
    echo "boot $n: sshd up after $((i*5))s; sshd -t failures per loop of 150: $r"
  else
    echo "boot $n: sshd NOT up after 300s"
    echo "---- serial of boot $n (last 60 lines)"
    tr -d '\000' < $b/smp-$n.log | tail -60
    echo "---- end"
  fi
  kill $qp 2>/dev/null; wait $qp 2>/dev/null
done
