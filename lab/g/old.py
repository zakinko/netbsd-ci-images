exec(open('/lib.py').read()); M8=8<<20; MB=1<<20; mode=open('/mode').read().strip(); who=open('/who').read().strip(); print(os.uname().release); BN='--bitmap=none'
A=[M8,M8+MB,M8+2*MB]; B=[M8,M8+MB,M8+MB,M8+3*MB,M8+3*MB]
def mk(name,ver,args,sz):
    def f():
        fs=files(sz,'o'); ds=loops(fs); create(ds,'--metadata=%s %s'%(ver,args),ok=False)
        if not os.path.exists(MD+'array_state') or rd(MD+'array_state') in('clear','inactive'): return
        wait(60); stamps(pos4(),1); print('SIZE',name,rd('/sys/block/md0/size')); sh('mdadm -E '+ds[0],ok=False); stop(); save('%s-%s'%(who,name),fs); unloop(ds)
    case('make '+name,f); [os.remove(p) for p in glob.glob('/w/o-*')]
if mode=='make':
    mk('r0-3','1.2','--level=0 --chunk=16 --layout=dangerous',A); mk('r0-5','1.2','--level=0 --chunk=16 --layout=dangerous',B); mk('v90-r0-3','0.90','--level=0 --chunk=16 --layout=dangerous',A); mk('v90-r0-5','0.90','--level=0 --chunk=16 --layout=dangerous',B); mk('r0-c12','1.2','--level=0 --chunk=12 --layout=dangerous',B); mk('r0-plain','1.2','--level=0 --chunk=16',A)
    mk('r1','1.2','--level=1 '+BN,[M8]*2); mk('r5','1.2','--level=5 --chunk=16 '+BN,[M8]*3); mk('r1-bm','1.2','--level=1 --bitmap=internal --bitmap-chunk=64K',[M8]*2); mk('r1-llbm','1.2','--level=1 --bitmap=lockless',[M8]*2); mk('r5-llbm','1.2','--level=5 --chunk=16 --bitmap=lockless',[M8]*3); mk('lin','1.2','--level=linear',A)
else:
    for k in sorted(set(os.path.basename(p).split('.m')[0] for p in glob.glob('/*.m0.ext.gz'))):
        def f():
            ver='0.90' if 'v90' in k else '1.2'
            for ly in ([None,1,2] if 'r0' in k and ver=='1.2' else [None]):
                L=sorted(glob.glob('/%s.m*.ext.gz'%k)); fs=['/w/o-%d'%i for i in range(len(L))]
                for a,b in zip(L,fs): load(a,b)
                if ly:
                    for p in fs: edit(p,ver,[(8,'I',field(p,ver,8,'I')|4096),(76,'I',ly)])
                R,ds=tries('%s layout=%s'%(k,ly),fs,ver,keep=True)
                if not R['run']: t=tally(readst(pos4())); print('READ',who,k,'layout field',ly,{x:y for x,y in sorted(t.items(),key=lambda z:-z[1])[:3]},'different values',len(t))
                stop(); unloop(ds)
        case('read '+k,f)
