# 0.90 members written by a machine of the other byte order: exchange the bytes of each word by hand and give them to this kernel
exec(open('/lib.py').read()); M8=8<<20
def swap(p,bm):
    o=sbo(p,'0.90')
    with open(p,'r+b') as f:
        f.seek(o); w=list(struct.unpack('>1024I',f.read(4096)))
        for a in (39,41): w[a],w[a+1]=w[a+1],w[a]
        f.seek(o); f.write(struct.pack('<1024I',*w))
        if bm: f.seek(o+4096+8); u=struct.unpack('>4I',f.read(16)); f.seek(o+4096+8); f.write(struct.pack('<4I',*u))
def chk(): wr(MD+'sync_action','check',True); wait(120); return rd(MD+'mismatch_cnt')
for k in sorted(set(os.path.basename(p).split('.m')[0] for p in glob.glob('/be-v090*.m0*'))):
    for bm in ((0,1) if 'bm' in k else (0,)):
        def f():
            L=sorted(glob.glob('/%s.m*.ext.gz'%k)); fs=['/w/i-%d'%i for i in range(len(L))]
            for a,b in zip(L,fs): load(a,b); swap(b,bm)
            tag='%s swapped%s'%(k,', bitmap uuid too' if bm else ''); R,ds=tries(tag,fs,'0.90',keep=True)
            if not R['run']: a=tally(readst(pos4())); wait(120); print('READ',tag,a,'after',tally(readst(pos4())),'mismatch','r0' in k or chk())
            stop(); sh('mdadm -E '+ds[0],ok=False); unloop(ds)
        case(k,f)
