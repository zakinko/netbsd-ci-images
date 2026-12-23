import subprocess
for c in ('modprobe -v raid456','modprobe -v crc32c_generic','modprobe -v libcrc32c','modprobe -v raid6_pq','modprobe -v xor','modprobe -v async_raid6_recov','modprobe -v raid456','cat /proc/sys/kernel/modprobe','ls /sbin/modprobe','lsmod','dmesg | tail -60'):
    p=subprocess.run(c,shell=True,capture_output=True,text=True); print('$',c,p.returncode,p.stdout,p.stderr)
