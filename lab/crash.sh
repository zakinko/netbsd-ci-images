#!/bin/bash
# crash.sh <name> <json>: record a run, then check it
N=$1; mkdir -p work/$N; echo "$2" > work/case.json; D=work/$N
nd=$(jq .disks work/case.json); sz=$(jq .size work/case.json); A=(); for i in $(seq 0 $((nd-1))); do A+=($sz); done
python3 lab/recsrv.py $D "${A[@]}" 4096 & P=$!; while [ ! -e $D/ready ]; do sleep 0.1; done
Q=(); for i in $(seq 0 $nd); do Q+=(-drive file=nbd:unix:$PWD/$D/n$i,format=raw,if=none,id=d$i,cache=none,werror=report,rerror=report -device virtio-blk-pci,drive=d$i); done
OUTDEV=vd$(printf "\\$(printf %o $((98+nd)))") TMO=300 bash lab/run.sh work/bzImage work/x86 lab/crash_rec.py $N-rec 1500 work/case.json -- "${Q[@]}"
touch $D/stop; wait $P; (printf "%016d" $(stat -c %s $D/log); cat $D/log) > $D/log2; truncate -s %4096 $D/log2
OUTDEV=vdb TMO=1200 bash lab/run.sh work/bzImage work/x86 lab/crash_chk.py $N-chk 6000 work/case.json -- -drive file=$D/log2,format=raw,if=none,id=l0,cache=unsafe -device virtio-blk-pci,drive=l0
cp work/case.json out/$N-case.json; xz -T0 -3 -c $D/log > out/$N.log.xz; rm -rf $D; grep -h SUMMARY out/$N-chk/log.txt
