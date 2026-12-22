#!/bin/bash
# Build Linux and the tree an external module needs: kernel.sh kasan|plain OUT
set -e
. $(dirname $0)/pins.sh
v=$1 out=$(realpath -m $2)
mkdir -p $out; w=$HOME/k; mkdir -p $w; cd $w
curl -fsSL https://cdn.kernel.org/pub/linux/kernel/v7.x/linux-$LINUX.tar.xz | tar xJ
cd linux-$LINUX
make -s x86_64_defconfig kvm_guest.config
c=./scripts/config
$c -d WERROR -d DEBUG_INFO_BTF -e DEBUG_INFO_NONE -e TRANSPARENT_HUGEPAGE \
   -e CRYPTO_LZ4 -e CRYPTO_DEFLATE -e BTRFS_FS -e CRC32 -e CRYPTO_XXHASH \
   -e CRYPTO_SHA256 -e EXT4_FS -e FUSE_FS -e BLK_DEV_LOOP -e NET_9P \
   -e NET_9P_VIRTIO -e 9P_FS -e VIRTIO_BLK -e VIRTIO_PCI -e DEVTMPFS \
   -e DEVTMPFS_MOUNT -e TLS -e NET_HANDSHAKE -e SUNRPC -e NFSD -e NFSD_V4 \
   -e NFS_FS -e EXPORTFS -e KALLSYMS_ALL -e DETECT_HUNG_TASK \
   -e BLK_DEV_WRITE_MOUNTED -e MAGIC_SYSRQ -e SERIAL_8250_CONSOLE \
   --set-val DEFAULT_HUNG_TASK_TIMEOUT 120 -d DRM -d SOUND -d USB_SUPPORT \
   -d WLAN -d WIRELESS -d ETHERNET
if [ $v = kasan ]; then
	$c -e KASAN -e KASAN_GENERIC -e KASAN_INLINE -e KASAN_VMALLOC \
	   -e PROVE_LOCKING -e DEBUG_ATOMIC_SLEEP -e DEBUG_LIST -e UBSAN \
	   -e UBSAN_BOUNDS -e DEBUG_VM -e FAULT_INJECTION -e FAILSLAB
fi
make -s olddefconfig
for o in TRANSPARENT_HUGEPAGE LZ4_COMPRESS LZ4_DECOMPRESS ZLIB_DEFLATE ZLIB_INFLATE XXHASH 9P_FS NET_HANDSHAKE BLK_DEV_WRITE_MOUNTED; do
	grep -q "^CONFIG_$o=y" .config || { echo "!! CONFIG_$o is not y"; exit 1; }
done
[ $v = plain ] || grep -E '^CONFIG_(KASAN|PROVE_LOCKING|LOCKDEP)=y' .config
make -s -j$(nproc) bzImage modules
cp arch/x86/boot/bzImage .config $out/
make -s run-command KBUILD_RUN_COMMAND='$(srctree)/scripts/package/install-extmod-build '$w/ktree
cp Module.symvers .config $w/ktree/ 2>/dev/null || true
tar -C $w -c ktree | zstd -q -T0 -o $out/ktree.tar.zst
ls -l $out
