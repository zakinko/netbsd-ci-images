# vdb base image, vdc aged, vdd+vde the two volume one.
. /h2/lib.sh
load $H2KO
for v in TEST SNAP1; do
	note "read $v"
	mnt /dev/vdb@$v $M ro || continue
	man $M /host/lx.$v; umnt
	cmp_ /host/df.$v /host/lx.$v
done
note "read aged"
mnt /dev/vdc@TEST $M ro && { man $M /host/lx.aged; umnt; cmp_ /host/df.aged /host/lx.aged; }
mnt /dev/vdc@ASNAP $M ro && { man $M /host/lx.asnap; umnt; cmp_ /host/df.asnap /host/lx.asnap; }
note "read two volumes"
mnt /dev/vdd:/dev/vde@TEST $M ro && { man $M /host/lx.multi; umnt; cmp_ /host/df.multi /host/lx.multi; }
note "random, parallel and mapped reads"
mnt /dev/vdb@TEST $M ro && {
python3 - <<'P' || rcall=1
import os, random, mmap, threading
p='/mnt/h2/big/mix.700m'; q='/mnt/h2/big/holes.3g'
bad=0
def t(seed):
    global bad
    r=random.Random(seed)
    for p_ in (p,q):
        fd=os.open(p_,os.O_RDONLY); s=os.fstat(fd).st_size
        m=mmap.mmap(fd,s,prot=mmap.PROT_READ)
        for i in range(300):
            o=r.randrange(s); n=r.randrange(1,300000)
            if os.pread(fd,n,o)!=m[o:o+n]: bad+=1
        os.close(fd)
l=[threading.Thread(target=t,args=(i,)) for i in range(4)]
[x.start() for x in l]; [x.join() for x in l]
print('pread against mmap: %d of 2400 differ'%bad)
raise SystemExit(bad!=0)
P
umnt; }
rmmod hammer2 || bad rmmod
exit $rcall
