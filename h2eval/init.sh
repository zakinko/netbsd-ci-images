#!/bin/bash
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin HOME=/root LC_ALL=C.UTF-8 TMPDIR=/t
mount -t proc proc /proc; mount -t sysfs sys /sys; mount -t tmpfs tmp /t; mount -t tmpfs run /run
mkdir -p /dev/shm; mount -t tmpfs shm /dev/shm; mount -t debugfs d /sys/kernel/debug
mount -t 9p -o trans=virtio,version=9p2000.L,msize=262144 host /host || echo "NO HOST SHARE"
ip link set lo up
cd /host
echo "guest: $(uname -r) $(nproc) cpus"
bash /host/job.sh > /host/job.log 2>&1
echo $? > /host/job.rc
dmesg > /host/dmesg.txt
sync -f /host; echo GUEST-DONE
# Nothing may be read from the disk once it is off.
echo o > /proc/sysrq-trigger; while :; do :; done
