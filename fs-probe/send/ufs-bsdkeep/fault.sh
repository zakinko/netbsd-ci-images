# Inside the VM: write to /dev/vda, let parts of it fail, and write on.
# fault.sh <44bsd|ufs2> <table> <stop|heal> <seed>
P=$(cd "$(dirname "$0")" && pwd); M=/run/ufs-m; mkdir -p $M; export IOERR=1
dm() { dmsetup suspend u; dmsetup load u; dmsetup resume u; }
good() { echo "0 $(blockdev --getsz /dev/vda) linear /dev/vda 0"; }
st() { awk -v m=$M '$2 == m { print substr($4, 1, 2) }' /proc/mounts; }
good | dmsetup create u --noudevsync
mount -t ufs -o ufstype=$1 /dev/dm-0 $M || exit 1
echo "S mounted $(st)"; python3 $P/work.py $M 150 $4 | sed 's/^/S /'; sync
dm < $2
echo "S now it fails"; python3 $P/work.py $M 300 $(($4 + 100)) 2>&1 | tail -2 | sed 's/^/S /'
dd if=/dev/zero of=$M/big bs=4096 seek=300 count=900 conv=notrunc 2>&1 | tail -1 | sed 's/^/S /'
sync; echo 3 > /proc/sys/vm/drop_caches; sync; echo "S while it fails $(st), I/O errors $(dmesg | grep -cE 'I/O error|lost async')"
dmesg | grep -iE 'ufs|WARNING|BUG' | grep -v 'Command line' | head -4 | sed 's/^/S   /'
if [ $3 = stop ]; then echo "S stopping"; sleep 1; echo b > /proc/sysrq-trigger; sleep 9; fi
good | dm
python3 $P/work.py $M 150 $(($4 + 200)) 2>&1 | tail -2 | sed 's/^/S /'
sync; echo "S healed $(st)"; umount $M && echo "S umounted"; dmsetup remove u
