# root は read-only のまま。/libexec を写して古い cleaner に替え、上に被せる
cp -Rp /libexec /var/shm/le; cp /k/lfs_cleanerd.11 /var/shm/le/lfs_cleanerd
mount -t null /var/shm/le /libexec; cmp /k/lfs_cleanerd.11 /libexec/lfs_cleanerd && echo "T old cleaner in place" > /dev/console
sh /lfs-img/pr/${LOAD:-rm.sh} -u "$@" & P=$!
i=0; while kill -0 $P 2>/dev/null; do
	i=$((i + 1)); [ $i -lt ${STUCK:-150} ] || { { echo "T stuck"; ps -axlww | grep -vE ' \[system\]|DK '; dmesg | tail -5; sysctl vfs.lfs.stats; for q in $(ps -axo pid,wchan | awk '$2 ~ /^(clean|prelock)/ {print $1}'); do echo "T bt $q"; echo "bt/t 0t$q" | timeout 20 crash; done; } > /dev/console 2>&1; sleep 2; echo CRASHNOW > /dev/console; sleep 10; }
	sleep 1; done
