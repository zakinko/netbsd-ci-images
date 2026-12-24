mount -t lfs /dev/${D}d /mnt
(for i in $(jot 100); do dd if=/dev/zero of=/mnt/g$i bs=8k count=20; done; sync; echo done > /var/shm/ok) &
for i in $(jot 60); do [ -f /var/shm/ok ] && break; sleep 1; done
[ -f /var/shm/ok ] && echo "wrote 100 files" || { echo STUCK; ps -axs -o pid,lid,lstate,wchan,ltime,comm; }
sleep 3; ps -axs -o pid,lid,lstate,wchan,ltime,comm | grep -i lfs
