#!/bin/bash
# One scene on the runner: scene.sh read|write|fill|kill|cut SEED
h=$(dirname $0); s=share; rc=0
echo "H2KO=$KO" > $s/vars; seed=$2
img() { zstd -q -dc vol/$1.img.zst | dd of=$1.img bs=1M conv=sparse status=none; truncate -s $2 $1.img; }
job() { { echo ". /host/vars"; cat $h/job-$1.sh; } > $s/job.sh; }
case $1 in
read)
	img base 8G; img aged 4G; img m0 2G; img m1 2G; sha256sum base.img aged.img m0.img m1.img > sums
	job read
	$h/qemu.sh env $s 7200 $(for i in base aged m0 m1; do echo "-drive file=$i.img,format=raw,if=virtio"; done) || rc=1
	cat $s/job.log; echo "== images after read-only mounts"; sha256sum -c sums || rc=1
	$h/fuse-read.sh env base.img TEST vol/df.TEST || rc=1
	$h/fuse-read.sh env base.img SNAP1 vol/df.SNAP1 || rc=1
	$h/fuse-read.sh env aged.img TEST vol/df.aged || rc=1
	$h/fuse-read.sh env m0.img TEST vol/df.multi m1.img || rc=1 ;;
write)
	img base 8G; truncate -s 12G ref.img; job write
	$h/qemu.sh env $s 14400 -drive file=base.img,format=raw,if=virtio -drive file=ref.img,format=raw,if=virtio,cache=unsafe || rc=1
	cat $s/job.log
	$h/fuse-read.sh env base.img TEST $s/lx.final || rc=1
	zstd -q -T0 base.img -o out/w.img.zst
	cp $s/lx.final out/w.want.TEST; cp vol/df.SNAP1 out/w.want.SNAP1; cp $s/lx.LSNAP out/w.want.LSNAP ;;
fill)
	img empty 4G; job fill
	$h/qemu.sh env $s 10800 -drive file=empty.img,format=raw,if=virtio || rc=1
	cat $s/job.log
	$h/fuse-read.sh env empty.img TEST $s/lx.fill || rc=1
	zstd -q -T0 empty.img -o out/f.img.zst; cp $s/lx.fill out/f.want.TEST ;;
kill)
	img crash 8G; job crashw
	$h/killloop.sh env $s crash.img out 8 || rc=1 ;;
craft)
	$h/craft.sh env $s out $((seed * 1000)) $((seed * 1000 + ${FUZZ:-250})) || rc=1 ;;
cut)
	img crash 8G; job crashw
	$h/cutloop.sh env $s crash.img out 60 60 $seed || rc=1 ;;
esac
exit $rc
