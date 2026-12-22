# For the jobs inside the guest.
H=/h2; M=/mnt/h2
rcall=0
note() { echo "== $*"; echo "== $*" > /dev/kmsg; }
bad() { echo "!! $*"; rcall=1; }
load() { insmod /host/hammer2${1:+-$1}.ko || { bad insmod; exit 1; }; }
mnt() { mkdir -p ${2:-$M}; timeout 300 mount -t hammer2 ${3:+-o $3} $1 ${2:-$M} || { bad "mount $1 $3 failed"; return 1; }; }
umnt() { timeout 600 umount ${1:-$M} || { bad "umount ${1:-$M} failed"; return 1; }; }
man() { python3 $H/manifest.py make $1 > $2; }
cmp_() { echo "-- $1 | $2"; python3 $H/manifest.py diff "$@" || rcall=1; }
