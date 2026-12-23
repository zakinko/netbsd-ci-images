# another system writes to an array with a bitmap, leaves the bitmap alone and raises the event count: what does Linux do afterwards
exec(open('/lib.py').read()); Mb=1<<20; print(os.uname().release); wr('/sys/module/raid456/parameters/start_dirty_degraded','1',True); V6=os.uname().release.startswith('7')
BM='--bitmap=internal --bitmap-chunk=64K'; LL='--bitmap=lockless'
def F(p,v,q,c): return field(p,v,q,c) if v!='0.90' else None
def w90(p,i):
    with open(p,'rb') as f: f.seek(sbo(p,'0.90')+4*i); return struct.unpack('<I',f.read(4))[0]
def e90(p,ch):
    o=sbo(p,'0.90')
    with open(p,'r+b') as f:
        f.seek(o); b=bytearray(f.read(4096)); s=struct.unpack_from('<I',b,152)[0]
        for i,x in ch:
            a=struct.unpack_from('<I',b,4*i)[0]; s=addsum(s,x) ; s=addsum(s,0xffffffff-a); struct.pack_into('<I',b,4*i,x)
        struct.pack_into('<I',b,152,s); f.seek(o); f.write(b)
ev=lambda p,v: w90(p,39)|w90(p,40)<<32 if v=='0.90' else field(p,v,200,'Q')
def setev(p,v,x): e90(p,[(39,x&0xffffffff),(40,x>>32)]+([(41,x&0xffffffff),(42,x>>32)] if w90(p,33)&1 else [])) if v=='0.90' else edit(p,v,[(200,'Q',x)])
bpos=lambda p,v: sbo(p,v)+(4096 if v=='0.90' else 512*field(p,v,96,'i'))
def bme(p,v):
    with open(p,'rb') as f: f.seek(bpos(p,v)); b=f.read(4096); return struct.unpack_from('<QQ',b,24)
def bits(p,v):
    with open(p,'rb') as f:
        f.seek(bpos(p,v)); b=f.read(4096+512)
        if b[4]==6: c={}; [c.__setitem__(x,c.get(x,0)+1) for x in b[1024:1024+512]]; return c
        return ''.join('%02x'%x for x in b[256:280])
def feat(p,v,on):
    if v=='0.90': s=w90(p,33); e90(p,[(33,s|0x100 if on else s&~0x100)])
    else: s=field(p,v,8,'I'); edit(p,v,[(8,'I',s|1 if on else s&~1)])
def info(fs,v): return [dict(ev=ev(p,v),bm=bme(p,v),pos=w90(p,43) if v=='0.90' else field(p,v,208,'Q'),st=w90(p,33) if v=='0.90' else field(p,v,8,'I'),bits=bits(p,v)) for p in fs]
do=lambda p,v: 0 if v=='0.90' else field(p,v,128,'Q')*512
def wrs(d): return int(rd('/sys/block/%s/stat'%d[5:]).split()[6])
def base(name,args,n,v,bm):
    fs=files([10*Mb]*n,'b'); ds=loops(fs); create(ds,'--metadata=%s %s %s'%(v,args,bm)); wait(60); wr(MD+'bitmap/time_base','1',True); P=list(pos4())[::4]; stamps(P,1); time.sleep(3.5); stop(); unloop(ds); return fs,P
def foreign(fs,v,W,ver,use=None,dirty=False):
    """write with the bitmap switched off, as a system that does not know it would"""
    use=use if use is not None else range(len(fs)); u=[fs[i] for i in use]; [feat(p,v,0) for p in u]; ds=loops(u); R=assemble(ds,v); assert not R['run'],R
    if dirty: wr(MD+'safe_mode_delay','0',True)
    wait(60); stamps(W,ver)
    if dirty: q=snap(u,'z')
    stop(); unloop(ds)
    if dirty: [shutil.move(a,b) for a,b in zip(q,u)]
    [feat(p,v,1) for p in u]
def alone(tag,fs,v,n,W,level,want):
    """read with members missing"""
    for use in ([[i] for i in range(n)] if level=='1' else [[j for j in range(n) if j!=i] for i in range(n)]):
        k=copy([fs[i] for i in use],'k'); u=loops(k); R=assemble(u,v)
        if R['run']: print('ALONE',tag,use,'did not start',R['run'])
        else: t=readst(W); print('ALONE',tag,use,tally(t),'WRONG %d'%sum(t[s] not in want for s in W),flush=True)
        stop(); unloop(u)
def chk(): wr(MD+'sync_action','check',True); wait(60); return rd(MD+'mismatch_cnt')
def tail(fs,v,n,W,level,want,tag):
    alone(tag,fs,v,n,W,level,want)
def job(name,args,n,v,bm):
    level=re.search(r'level=(\d+)',args).group(1); b0,P=base(name,args,n,v,bm); r=random.Random(5); W=sorted(r.sample(P,40)); print('BASE',name,info(b0,v)); B=max(bme(p,v)[0] for p in b0); short='%s'%name
    for k in (0,1,2,3):
        def clean():
            q=copy(b0,'q'); foreign(q,v,W,2); [setev(p,v,B+k) for p in q]; R,ds=tries('%s clean +%d'%(short,k),q,v,keep=True); wait(60); t=readst(W); m=chk(); print('CLEAN',short,k,'run',R['run'],'sync',R['sync_action'],tally(t),'mismatch',m); stop(); unloop(ds); print('   ',info(q,v)[0]); tail(q,v,n,W,level,(2,),'%s clean +%d'%(short,k))
        case('%s clean +%d'%(short,k),clean)
        def dirty():
            q=copy(b0,'q'); foreign(q,v,W,2,dirty=True); [setev(p,v,B+k) for p in q]
            with open(b0[1],'rb') as f: f.seek(do(q[1],v)); old=f.read(4*Mb)
            with open(q[1],'r+b') as f: f.seek(do(q[1],v)); f.write(old)
            print('   before',info(q,v)[0]); R,ds=tries('%s dirty +%d'%(short,k),q,v,keep=True); wait(60); t=readst(W); w=[wrs(d) for d in ds]; m=chk(); print('DIRTY',short,k,'run',R['run'],'sync',R['sync_action'],tally(t),'mismatch',m,'written',w); stop(); unloop(ds); T=t; 
            for use in ([[i] for i in range(n)] if level=='1' else [[j for j in range(n) if j!=i] for i in range(n)]):
                kk=copy([q[i] for i in use],'k'); u=loops(kk); R=assemble(u,v); x=readst(W) if not R['run'] else {}; print('ALONE %s dirty +%d'%(short,k),use,R['run'],tally(x),'WRONG %d'%sum(x.get(s)!=T[s] for s in W)); stop(); unloop(u)
        case('%s dirty +%d'%(short,k),dirty)
    # member 1 away. first under Linux (bits are kept for it), then the other system writes elsewhere
    b1=copy(b0,'a'); ds=loops(b1); assemble(ds,v); wr(MD+'bitmap/time_base','1',True); W1=sorted(set(r.sample(P,6))-set(W)); sh('mdadm /dev/md0 --fail %s'%ds[1]); time.sleep(.3); sh('mdadm /dev/md0 --remove %s'%ds[1]); stamps(W1,2); time.sleep(3); stop(); unloop(ds); print('AWAY',short,info(b1,v)); B1=max(bme(p,v)[0] for i,p in enumerate(b1) if i!=1); rest=[i for i in range(n) if i!=1]
    for src,bx,WW in (('linux',b1,sorted(W+W1)),('other',b0,W)):
        for k in (0,1,2,3):
            for how in ('later','all','mdadm','dirty') if k in(1,3) else ('later',):
                tag='%s away-%s +%d %s'%(short,src,k,how)
                def away():
                    q=copy(bx,'q'); foreign(q,v,W,2,use=rest,dirty=how=='dirty'); e=ev(q[1],v); [setev(q[i],v,max((B1 if src=='linux' else B)+k,e+2 if src=='other' else 0)) for i in rest]; print('   before',info(q,v)); kmsg(tag); ds=loops(q)
                    if how=='mdadm': sh('mdadm -A /dev/md0 --run '+' '.join(ds),ok=False)
                    else: R=assemble(ds if how=='all' else [ds[i] for i in rest],v); print(tag,json.dumps(R))
                    wait(60); s0=rd(MD+'degraded'); w0=wrs(ds[1])
                    if s0!='0':
                        o=sh('mdadm /dev/md0 --re-add '+ds[1],ok=False)
                        if 'not possible' in o or 'annot' in o: sh('mdadm /dev/md0 --add '+ds[1],ok=False)
                    time.sleep(.5); wait(60); t=readst(WW); print('AWAY',tag,'degraded before',s0,'after',rd(MD+'degraded'),'copied sectors',wrs(ds[1])-w0,tally(t),'mismatch',chk(),dmesg(tag)[-4:]); stop(); unloop(ds); tail(q,v,n,WW,level,(2,),tag)
                case(tag,away)
    # rebuild of member 1 steered by the bitmap, interrupted
    for kind in ('bitmap','whole'):
        b2=copy(b0,'c'); ds=loops(b2); assemble(ds,v); wr(MD+'bitmap/time_base','1',True); sh('mdadm /dev/md0 --fail %s'%ds[1]); time.sleep(.3); sh('mdadm /dev/md0 --remove %s'%ds[1]); stamps(P,2); time.sleep(2.5); wr('/proc/sys/dev/raid/speed_limit_max','1200'); wr('/proc/sys/dev/raid/speed_limit_min','900')
        if kind=='whole': sh('mdadm --zero-superblock '+ds[1])
        sh('mdadm /dev/md0 --%s %s'%('re-add' if kind=='bitmap' else 'add',ds[1]),ok=False); time.sleep(2.2); print('PROGRESS',rd(MD+'sync_completed'),rd(MD+'sync_action')); wr(MD+'sync_action','frozen'); time.sleep(.3); stop(); unloop(ds); wr('/proc/sys/dev/raid/speed_limit_max','2000000'); I=info(b2,v); print('HALF',short,kind,I); 
        if v=='0.90' or not I[1]['st']&2: continue
        pp=field(b2[1],v,152,'Q'); B2=max(bme(p,v)[0] for p in b2)
        for upd in ('raised','raised, 152=0','raised, no 128','left alone'):
            def half():
                tag='%s half-%s %s'%(short,kind,upd); q=copy(b2,'q'); foreign(q,v,W,3,use=rest)
                X=B2+2; [setev(q[i],v,X) for i in rest]
                if upd!='left alone':
                    if level=='1':   # the other system also writes to the rebuilding member below its position
                        with open(q[1],'r+b') as f:
                            for s in W:
                                if s+8<=pp: f.seek(do(q[1],v)+s*512); f.write(stampb(s,3))
                    elif upd=='raised': pass
                    ch=[(200,'Q',X)]
                    if '152=0' in upd: ch+=[(152,'Q',0)]
                    if 'no 128' in upd: ch+=[(8,'I',field(q[1],v,8,'I')&~128)]
                    edit(q[1],v,ch); [edit(q[i],v,[(256+2*field(q[1],v,160,'I'),'H',1)]) for i in rest]
                print('   before',info(q,v)); R,ds=tries(tag,q,v,keep=True); wait(60)
                if rd(MD+'degraded')!='0': sh('mdadm /dev/md0 --re-add '+ds[1],ok=False); time.sleep(.5); wait(60)
                print('HALF',tag,'position',pp,'degraded',rd(MD+'degraded'),'copied',wrs(ds[1]),'mismatch',chk(),dmesg(tag)[-3:]); stop(); unloop(ds); tail(q,v,n,W,level,(3,),tag)
            case('half %s %s %s'%(short,kind,upd),half)
    [os.remove(p) for p in glob.glob('/w/[a-z]-*')]
ON=open('/only').read().split() if os.path.exists('/only') else None; _j=job
def job(n,*a): (ON is None or n in ON) and _j(n,*a)
job('r1','--level=1',2,'1.2',BM); job('r1-0.90','--level=1',2,'0.90',BM); job('r5','--level=5 --chunk=16',3,'1.2',BM); job('r10','--level=10 --chunk=16',4,'1.2',BM); job('r6','--level=6 --chunk=16',4,'1.2',BM)
if V6: job('r1-v6','--level=1',2,'1.2',LL); job('r5-v6','--level=5 --chunk=16',3,'1.2',LL)
