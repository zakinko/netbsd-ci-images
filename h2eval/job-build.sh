# Build the module in the guest, once as shipped and once with its assertions.
. /h2/lib.sh
cp -r /host/src /t/src; cd /t/src/src/sys/fs/hammer2
make -j4 KDIR=/ktree > /host/build.log 2>&1 || { tail -40 /host/build.log; exit 1; }
cp hammer2.ko /host/hammer2.ko
make KDIR=/ktree clean > /dev/null 2>&1
make -j4 KDIR=/ktree HAMMER2_INVARIANTS=1 > /host/build-inv.log 2>&1 || { tail -40 /host/build-inv.log; exit 1; }
cp hammer2.ko /host/hammer2-inv.ko
echo "warnings: $(grep -c warning: /host/build.log)"
grep warning: /host/build.log | head
modinfo /host/hammer2.ko; insmod /host/hammer2.ko && grep hammer2 /proc/filesystems && rmmod hammer2 && echo "loads and unloads"
