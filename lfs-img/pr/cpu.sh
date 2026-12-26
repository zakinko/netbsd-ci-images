# cpu.sh N NEWFSARGS...  the load of rewrz.sh, then how much the cleaner works when nobody writes any more
n=$1; shift
newfs_lfs -F "$@" /dev/r${D}d
mount -t lfs /dev/${D}d /mnt
mkdir /mnt/a /mnt/b
for i in $(jot $n); do dd if=/dev/zero of=/mnt/a/$i bs=64k count=16; done
sync; df -k /mnt | tail -1
c() { echo "T cpu $1 $(ps -axs -o lname,ltime | grep '^lfs_clean') $(sysctl -n vfs.lfs.stats.segs_reclaimed)" > /dev/console; }
c start
while [ ! -f /var/shm/stop ]; do
	for i in $(jot 40); do dd if=/dev/zero of=/mnt/b/$i bs=8k count=4; done
	sync
done 2>/dev/null & w=$!
/k/loop /mnt 40 $(ls -i /mnt/a | awk '{ print $1 }')
c load; touch /var/shm/stop; sleep 20; c idle0; sleep 40; c idle40
[ ! -x /k/segs ] || /k/segs /mnt 0 > /dev/console 2>&1
wait $w; sync; echo "T cpu done" > /dev/console
