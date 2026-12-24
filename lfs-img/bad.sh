#!/bin/sh
# bad.sh NAME MB badsum|badeio [NEWFSARGS...]: 書いた volume の summary を一つ壊すか読めなくして、cleaner に掃除させる
N=$1; MB=$2; K=$3; shift 3
sh lfs-img/run.sh $N $MB pr:badmk "$@"
python3 lfs-img/bad.py res/$N.img $K > bad.conf; cat bad.conf | sed "s/^/$N bad| /"
[ $K = badeio ] && export PFX=blkdebug:bad.conf:
TMO=300 sh lfs-img/run.sh $N $MB pr:badrw
