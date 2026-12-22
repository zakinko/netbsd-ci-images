# make arrays on this machine, or read those of a machine with the other byte order
exec(open('/lib.py').read())
mode=open('/mode').read().strip(); M8=8<<20; print(sys.byteorder,os.uname()); wr('/sys/module/raid0/parameters/default_layout','2',True)
S={}
def s(name,ver,args,n,sizes=None): S[name]=(ver,args,n,sizes or [M8]*n)
BI='--bitmap=internal --bitmap-chunk=64K'; BN='--bitmap=none'
for v in ('0.90','1.0','1.1','1.2'):
    t='v'+v.replace('.','')
    s(t+'-r1',v,'--level=1 '+BN,2); s(t+'-r1-bm',v,'--level=1 '+BI,2); s(t+'-r5',v,'--level=5 --chunk=16 '+BN,3)
    if v in('0.90','1.2'):
        s(t+'-r5-bm',v,'--level=5 --chunk=16 '+BI,3); s(t+'-r6',v,'--level=6 --chunk=16 '+BN,5); s(t+'-r10',v,'--level=10 --chunk=16 --layout=f2 '+BN,4); s(t+'-r0',v,'--level=0 --chunk=16',2); s(t+'-lin',v,'--level=linear --rounding=16',2)
s('v12-r0-alt','1.2','--level=0 --chunk=16 --layout=alternate',3,[M8,M8+(1<<20),M8+(2<<20)])
def hexbm(p,ver,q):
    with open(p,'rb') as f: f.seek(sbo(p,ver)+q); return f.read(320)
def bmoff(p,ver): return 4096 if ver=='0.90' else field(p,ver,96,'i')*512
def make():
    for name,(ver,args,n,sz) in S.items():
        def f():
            fs=files(sz,name); ds=loops(fs); create(ds,'--metadata=%s %s'%(ver,args)); wait(120); stamps(pos4(),0)
            sh('mdadm -E '+ds[0]); stop(); save(mode+'-'+name+'-clean',fs)
            if '-r0' in name or 'lin' in name: unloop(ds); return
            sh('mdadm -A /dev/md0 --run '+' '.join(ds)); wr(MD+'safe_mode_delay','100'); stamps([0,40*8,136*8,1000*8],1); snap(fs,'s'); save(mode+'-'+name+'-dirty',['/w/s-%d'%i for i in range(n)]); print('clean?',rd(MD+'array_state')); stop(); unloop(ds)
            if name in('v090-r1-bm','v12-r1-bm'):   # the same array with a version 3 bitmap
                for p in fs:
                    with open(p,'r+b') as g: g.seek(sbo(p,ver)+bmoff(p,ver)+4); g.write(struct.pack('<I',3))
                R,ds=tries('v3-'+name,fs,ver,keep=True); wr(MD+'safe_mode_delay','100'); wr(MD+'bitmap/time_base','60')
                stamps([0,16*5*8,16*9*8,16*70*8,16*101*8],2); q=snap(fs,'s'); save(mode+'-'+name+'-v3dirty',q)
                for p in q: b=hexbm(p,ver,bmoff(p,ver)); print('BM',b[:72].hex(),b[256:].hex())
                stop(); unloop(ds)
        case(name,f)
        for p in glob.glob('/w/*-[0-9]'): os.remove(p)
def fetch(k): 
    L=sorted(glob.glob('/%s.m*.ext.gz'%k)); fs=['/w/i-%d'%i for i in range(len(L))]
    for a,b in zip(L,fs): load(a,b)
    return fs
def readall(tag,R):
    if R['run']: return
    P=pos4(); a=tally(readst(P)); wait(120); b=tally(readst(P)); wr(MD+'sync_action','check',True); wait(120); print('READ',tag,'at first',a,'after resync',b,'mismatch',rd(MD+'mismatch_cnt'))
def read():
    src='be' if mode=='le' else 'le'
    for name,(ver,args,n,sz) in S.items():
        for st in ('clean','dirty','v3dirty'):
            if not glob.glob('/%s-%s-%s.m0*'%(src,name,st)): continue
            def f():
                k='%s-%s-%s'%(src,name,st); fs=fetch(k); ds=loops(fs)
                if st=='clean': sh('mdadm -E '+ds[0],ok=False)
                if st=='v3dirty':     # make the copies differ, to see which chunks are repaired
                    with open(fs[1],'r+b') as g:
                        o=0 if ver=='0.90' else field(fs[1],ver,128,'Q')*512; size=field(fs[1],ver,80,'Q')*512 if ver!='0.90' else M8-65536*2
                        for a in range(0,size,65536): g.seek(o+a+4096); g.write(b'X'*4096)
                unloop(ds); 
                if ver=='0.90':
                    tries(k+'-kernel',fs,ver); ds=loops(fs); sh('mdadm -A /dev/md0 --run --update=byteorder '+' '.join(ds),ok=False); R=dict(run=0 if os.path.exists('/sys/block/md0/md/array_state') and rd(MD+'array_state') not in('clear','inactive') else 1)
                    print('after byteorder',rd(MD+'array_state'),rd(MD+'resync_start'))
                else: R,ds=tries(k,fs,ver,keep=True)
                readall(k,R)
                if st=='v3dirty':
                    stop()
                    with open(fs[1],'rb') as g:
                        bad=[]
                        for a in range(0,size,65536):
                            g.seek(o+a+4096)
                            if g.read(4096)==b'X'*4096: bad.append(a>>16)
                    print('NOT REPAIRED',len(bad),'of',size>>16,'repaired',[i for i in range(size>>16) if i not in bad])
                elif st=='clean' and not R['run']: stop(); save(mode+'-after-'+k,fs)
                stop(); unloop(ds)
            case('read '+name+' '+st,f)
            for p in glob.glob('/w/*-[0-9]'): os.remove(p)
make() if open('/what').read().strip()=='make' else read()
