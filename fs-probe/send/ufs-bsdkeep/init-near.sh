#!/bin/sh
# As init, on a root of its own
mount -t proc proc /proc; mount -t sysfs sys /sys; mount -t devtmpfs dev /dev 2> /dev/null; mount -t tmpfs run /run
sh /p/near.sh ufs2 /dev/vdb $(sed 's/.*near=\([a-z]*\).*/\1/' /proc/cmdline); sync; echo o > /proc/sysrq-trigger; sleep 60
