# Inside the VM: change files on /dev/vda and stop dead in the middle.
# crash.sh <44bsd|ufs2> <seconds> <seed>
P=$(cd "$(dirname "$0")" && pwd); M=/run/ufs-m; mkdir -p $M
mount -t ufs -o ufstype=$1 /dev/vda $M || exit 1
grep $M /proc/mounts
python3 $P/work.py $M 100000 $3 & 
(while sleep 1; do sync; done) &
sleep $2
grep $M /proc/mounts; echo "stopping"
echo b > /proc/sysrq-trigger
