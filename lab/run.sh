#!/bin/bash
# run.sh <kernel> <rootdir> <main.py> <out name> <memory MB> [extra files...] -- [qemu args]
# the output disk comes last; OUTDEV names it as the guest sees it
set -e
K=$1 R=$2 P=$3 O=$4 MEM=$5; shift 5; X=(); while [ $# -gt 0 ] && [ "$1" != -- ]; do X+=("$1"); shift; done; shift || true
mkdir -p work out; W=work/root.$O; rm -rf $W; cp -a $R $W; cp lab/init $W/init; chmod 755 $W/init; cp lab/lib.py $W/lib.py; cp $P $W/main.py; for f in "${X[@]}"; do cp $f $W/; done
echo ${OUTDEV:-vda} > $W/outdev; (cd $W; find . | cpio -o -H newc -R 0:0 --quiet | gzip -1) > work/$O.initrd; rm -rf $W
rm -f work/$O.img; truncate -s ${OUTSZ:-600M} work/$O.img
timeout ${TMO:-1500} ${QEMU:-qemu-system-x86_64 -accel kvm -cpu host} -smp 2 -m $MEM -nographic -no-reboot -net none -kernel $K -initrd work/$O.initrd \
  -append "console=${CON:-ttyS0} panic=5 quiet log_buf_len=4M" "$@" -drive file=work/$O.img,format=raw,if=none,id=outd,cache=unsafe -device ${VB:-virtio-blk-pci},drive=outd </dev/null > out/$O.console 2>&1 || true
n=$(head -c 16 work/$O.img | tr -d '\0'); if [ -n "$n" ]; then mkdir -p out/$O; tail -c +17 work/$O.img | head -c $((10#$n)) | tar xzf - -C out/$O; else echo "NO OUTPUT $O"; tail -30 out/$O.console; fi; rm -f work/$O.img work/$O.initrd
