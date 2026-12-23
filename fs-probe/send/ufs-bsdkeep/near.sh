# Inside the VM: near.sh <ufs2|44bsd> <device> <dir|file|gone|cut>
P=$(cd "$(dirname "$0")" && pwd); M=/run/ufs-m; mkdir -p $M
echo "S page $(getconf PAGESIZE)"; mount -t ufs -o ufstype=$1 $2 $M || exit 1
grep $M /proc/mounts | sed 's/^/S /'
python3 $P/near.py $3 $M 2>&1; umount $M; r=ro; [ $3 = cut ] && r=rw; mount -t ufs -o $r,ufstype=$1 $2 $M
python3 $P/near.py check $M 2>&1; umount $M; echo "S done"
dmesg | grep -iE 'ufs|WARNING|BUG' | grep -v 'Command line' | head -5 | sed 's/^/S   /'
