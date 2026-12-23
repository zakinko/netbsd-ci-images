#!/bin/sh
# As init, on a root of its own
mount -t proc proc /proc; mount -t sysfs sys /sys; mount -t devtmpfs dev /dev 2> /dev/null; mount -t tmpfs run /run
sh /p/near.sh ufs2 /dev/vdb; sync; echo o > /proc/sysrq-trigger; sleep 60
