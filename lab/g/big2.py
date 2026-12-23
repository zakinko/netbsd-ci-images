exec(open('/lib.py').read()); T=1<<40; ON=open('/only').read().strip()
def spots(edges):
    n=int(rd('/sys/block/md0/size')); r=random.Random(5); P=set([0,(n-8)//8*8])
    for e in list(edges)+[1<<k for k in range(28,37)]+[3<<31,5<<31]:
        for d in (-16,-8,0,8): P.add(e//8*8+d)
    for _ in range(200): P.add(r.randrange(n)//8*8)
    return sorted(p for p in P if 0<=p<=n-8)
def one(name,ver,args,sizes,dirty=False,extra=''):
    if ('v90' if 'v90' in name else 'size')!=ON: return
    def f():
        fs=files(sizes,'b'); ds=loops(fs); o=create(ds,'--metadata=%s %s'%(ver,args),extra,ok=False)
        if rd(MD+'array_state') in('clear','inactive') or not os.path.exists(MD+'array_state'): unloop(ds); return
        P=spots([s//512 for s in sizes]+[sum(sizes[:i])//512 for i in range(1,len(sizes)+1)]); print('SIZE',name,rd('/sys/block/md0/size'),'component',rd(MD+'component_size'),rd('/proc/mdstat').replace('\n',' | ')); stamps(P,3); print('READ',tally(readst(P)))
        sh('mdadm -E %s'%ds[0],ok=False)
        if dirty: snap_needed=1; wr(MD+'safe_mode_delay','100'); stamps(P[:3]+P[-3:],4); os.sync(); save('big-'+name+'-dirty',fs)
        stop(); save('big-'+name,fs); R,ds2=tries('big-'+name,fs,ver,keep=True); 
        if not R['run']: print('READ again',tally(readst(P)))
        stop(); unloop(ds2); unloop(ds)
    case(name,f); [os.remove(p) for p in glob.glob('/w/b-*')]
BI='--bitmap=internal'; BN='--bitmap=none'; AC=' --assume-clean '
t3=[3*T]*4
for v in ('1.0','1.1','1.2'): one('r1-3t-v'+v,v,'--level=1'+AC+BI,[3*T]*2,dirty=v=='1.2')
one('r1-3t5t','1.2','--level=1'+AC+BN,[3*T,5*T]); one('r5-3t','1.2','--level=5 --chunk=512'+AC+BI,t3,True); one('r5-3t-la','1.2','--level=5 --chunk=64 --layout=la'+AC+BN,t3); one('r6-3t','1.2','--level=6 --chunk=512'+AC+BN,[3*T]*5); one('r4-3t','1.2','--level=4 --chunk=64'+AC+BN,t3)
for l in('n2','f2','o2'): one('r10-%s-3t'%l,'1.2','--level=10 --chunk=512 --layout=%s%s%s'%(l,AC,BI),t3,l=='f2')
one('r0-3t5t','1.2','--level=0 --chunk=512 --layout=alternate',[3*T,3*T,5*T,5*T]); one('r0-3t5t-orig','1.2','--level=0 --chunk=512 --layout=original',[3*T,3*T,5*T,5*T]); one('lin-3t','1.2','--level=linear',[3*T,2*T,3*T])
one('r5-arr','1.2','--level=5 --chunk=64'+AC+BN,[T*3//2]*4); one('r0-arr','1.2','--level=0 --chunk=64',[T]*3); one('lin-arr','1.2','--level=linear',[T]*3)
for s,t in ((3*T,'3t'),(5*T,'5t'),(4*T,'4t')):
    one('v90-r1-'+t,'0.90','--level=1'+AC+BN,[s]*2); one('v90-r5-'+t,'0.90','--level=5 --chunk=64'+AC+BN,[s]*3); one('v90-r0-'+t,'0.90','--level=0 --chunk=64',[s]*2); one('v90-lin-'+t,'0.90','--level=linear',[s]*2)
one('v90-r1-5t-cut','0.90','--level=1 --size=%d'%(4*T//1024-128)+AC+BN,[5*T]*2); one('v90-r1-5t-cut2','0.90','--level=1 --size=%d'%(4*T//1024-64)+AC+BN,[5*T]*2); one('v90-r1-bm-3t','0.90','--level=1'+AC+BI,[3*T]*2)
# many members
m=3<<20; D=' --data-offset=1024 '
def many(name,ver,args,n,sz=m,full=True):
    if ON!='many': return
    def f():
        fs=files([sz]*n,'b'); ds=loops(fs); create(ds,'--metadata=%s %s'%(ver,args)); P=pos4(); print('SIZE',name,len(P)*8); stamps(P,3); sh('mdadm -E %s'%ds[0]); stop(); save('many-'+name,fs); R,_=tries('many-'+name,fs,ver,keep=True)
        if not R['run']: print('READ again',tally(readst(P))); n<200 and wr(MD+'sync_action','check',True); wait(300); print('mismatch',rd(MD+'mismatch_cnt'))
        stop(); unloop(ds)
    case('many-'+name,f); [os.remove(p) for p in glob.glob('/w/b-*')]
for n in (8,9,12): many('r6-%d'%n,'1.2','--level=6 --chunk=16'+D+BN,n)
for l in('ls','ra'): many('r6-20-'+l,'1.2','--level=6 --chunk=8 --layout=%s'%l+D+BN,20)
many('r5-9','1.2','--level=5 --chunk=16'+D+BN,9); many('r1-9','1.2','--level=1'+D+BN,9); many('r10-13','1.2','--level=10 --chunk=16 --layout=n3'+D+BN,13); many('r0-30','1.2','--level=0 --chunk=16'+D,30)
many('v90-r5-27','0.90','--level=5 --chunk=16 '+BN,27); many('v90-r5-28','0.90','--level=5 --chunk=16 '+BN,28)
many('r5-130','1.2','--level=5 --chunk=8'+D+BN,130,2<<20); many('r6-130','1.0','--level=6 --chunk=8 '+BN,130,1<<20); many('r6-255','1.2','--level=6 --chunk=4'+D+BN,255,2<<20); many('r1-200','1.2','--level=1 --assume-clean'+D+BN,200,1<<20); many('r0-390','1.2','--level=0 --chunk=8'+D,390,1<<20); many('r1-385','1.0','--level=1 --assume-clean '+BN,385,1<<20)
