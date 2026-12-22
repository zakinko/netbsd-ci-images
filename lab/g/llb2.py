exec(open('/lib.py').read()); Mb=1<<20
def one(name,args,n,bm):
    def f():
        fs=files([12*Mb]*n,'l'); ds=loops(fs); create(ds,'--metadata=1.2 %s --assume-clean --bitmap=%s'%(args,bm)); P=pos4(); stamps(P,1); time.sleep(1)
        sh('mdadm /dev/md0 --fail '+ds[1]); r=random.Random(3); W=sorted(r.sample(list(P),200)); stamps(W,2); sh('mdadm /dev/md0 --remove '+ds[1]); kmsg('re'); sh('mdadm /dev/md0 --re-add '+ds[1],ok=False); time.sleep(1); wait(60); time.sleep(4)
        print('AFTER',name,bm,'state',rd(MD+'dev-%s/state'%ds[1][5:]),rd(MD+'dev-%s/recovery_start'%ds[1][5:]),'degraded',rd(MD+'degraded'),dmesg('re')); print(open('/proc/mdstat').read())
        if 'lock' in bm: print(rd(MD+'llbitmap/bits').replace('\n',' | '))
        a=readst(P); print('READ all members',tally(a),'stale',sum(a[s]!=2 for s in W)); wr(MD+'sync_action','check'); wait(60); print('RESULT',name,bm,'mismatch',rd(MD+'mismatch_cnt')); stop()
        for miss in ([0],[2],[0,2],[0,3],[3]):
            if max(miss)>=n: continue
            k=copy(fs,'c'); u=loops([p for i,p in enumerate(k) if i not in miss]); wr('/sys/module/raid456/parameters/start_dirty_degraded','1',True); R=assemble(u,'1.2')
            if not R['run']: b=readst(P); print('RESULT',name,bm,'without',miss,'degraded',R['degraded'],tally(b),'stale at',sum(b[s]!=2 for s in W),'of',len(W),[s for s in W if b[s]!=2][:6])
            stop(); unloop(u)
        unloop(ds)
    case('readd %s %s'%(name,bm),f); [os.remove(p) for p in glob.glob('/w/[lc]-*')]
for bm in ('lockless','internal --bitmap-chunk=64K'):
    for l in ('n2','f2','o2','n3','f3'): one('r10-'+l,'--level=10 --chunk=16 --layout='+l,4,bm)
    one('r1','--level=1',3,bm); one('r5','--level=5 --chunk=16',4,bm); one('r6','--level=6 --chunk=16',5,bm)
