#!/bin/sh
# ubuntu で走る: rootlog.sh <版> <image> <log>: ffs の root をその image から起動する。
# KILLME を見たら 3 秒後に殺す。END か時間切れまで待つ。
rm -f $3; qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 2 -m 2048 -kernel in/$1/netbsd -append "console=com root=ld0d" \
    -drive if=none,id=k0,format=raw,file=$2 -device virtio-blk-pci,drive=k0 -display none -serial file:$3 -monitor none -no-reboot &
q=$!; n=0
while kill -0 $q 2> /dev/null && [ $n -lt 300 ]; do
	if grep -aq '^T KILLME' $3 2> /dev/null; then sleep 3; break; fi
	sleep 1; n=$((n + 1))
done
kill -9 $q 2> /dev/null; wait $q 2> /dev/null
tr -d '\r' < $3 | sed -n '/root file system type/,$p' | head -90 | sed 's/^/R | /'; echo "R waited $n"
