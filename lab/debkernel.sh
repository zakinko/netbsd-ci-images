#!/bin/bash
# debkernel.sh <url> <root> <new root> <kernel file>: the user land of <root> with the modules of a Debian kernel
set -e; T=$(mktemp -d -p work); curl -sSfL -o $T/k.deb "$1"; dpkg-deb -x $T/k.deb $T/x; cp $T/x/boot/vmlinuz-* $4; rm -rf $3; cp -a $2 $3; L=$(find $T/x -type d -path '*lib/modules' | head -1); V=$(ls $L)
mkdir -p $3/lib/modules/$V; for d in drivers/md drivers/block drivers/virtio lib crypto arch fs/configfs fs/fscache drivers/dax; do [ -d $L/$V/kernel/$d ] || continue; mkdir -p $3/lib/modules/$V/kernel/$d; cp -a $L/$V/kernel/$d/. $3/lib/modules/$V/kernel/$d/; done
cp $L/$V/modules.builtin* $L/$V/modules.order $3/lib/modules/$V/ 2>/dev/null || true; find $3/lib/modules -name '*.xz' -exec xz -d {} +; depmod -b $PWD/$3 $V; du -sh $3/lib/modules; rm -rf $T
