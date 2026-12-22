bash lab/rootfs.sh s390x work/s390 linux-lts >/dev/null || true
ls -la work/s390/boot work/s390/lib/modules; K=$(ls work/s390/boot/vmlinuz*|head -1); V=$(ls work/s390/lib/modules|head -1)
sudo apt-get -qy install qemu-system-misc qemu-system-s390x kmod >/dev/null 2>&1 || sudo apt-get -qy install qemu-system-misc kmod >/dev/null
depmod -b work/s390 $V; qemu-system-s390x --version|head -1
find work/s390/lib/modules -name '*.ko*' | grep -vE '/(md|block|virtio|loop|raid6|xor|dm)[^/]*/|raid|xor|virtio|loop|dax|libcrc|crc' | xargs rm -f
cp $K work/ks390; rm -rf work/s390/boot
s390() { QEMU="qemu-system-s390x -accel tcg -cpu max" CON=ttysclp0 VB=virtio-blk-ccw TMO=2400 bash lab/run.sh work/ks390 work/s390 lab/g/be.py "$@"; }
x86() { bash lab/run.sh work/bzImage work/x86 lab/g/be.py "$@"; }
echo make > work/what; echo be > work/mode; s390 be-make 2500 work/what work/mode; echo le > work/mode; x86 le-make 2500 work/what work/mode
echo read > work/what; x86 le-read 3000 work/what work/mode out/be-make/be-*.ext.gz; echo be > work/mode; s390 be-read 3000 work/what work/mode out/le-make/le-*.ext.gz
