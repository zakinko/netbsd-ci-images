exec(open('/lib.py').read()); V='1.2'; Mb=1<<20; BN='--bitmap=none'; BI='--bitmap=internal --bitmap-chunk=64K'
_b=[0]
def base(args,n,v=V,sz=8*Mb):
    _b[0]+=1; fs=files([sz]*n,'m%d'%_b[0]); ds=loops(fs); create(ds,'--metadata=%s %s'%(v,args)); wait(60); stamps(pos4(),1); stop(); unloop(ds); return fs
def go(tag,fs,mod,v=V,use=None,body=None):
    q=copy(fs,'q'); mod(q); u=[q[i] for i in (use if use is not None else range(len(q)))]; R,ds=tries(tag,u,v,keep=True)
    if not R['run']: print('READ',tag,tally(readst(pos4()))); body and body(ds,u); wait(60)
    stop(); unloop(ds); return q
E_=lambda ch,v=V:(lambda q:[edit(p,v,ch) for p in q]); FL=lambda p,v=V:field(p,v,8,'I')
r1=base('--level=1 '+BN,2); r10=base('--level=1 '+BN,2,'1.0')
def odd():    # an odd number of table entries
    n=field(r1[0],V,220,'I'); print('max_dev',n)
    def g(k,tail,count): 
        def m(q):
            for p in q:
                o=sbo(p,V)
                with open(p,'r+b') as f:
                    f.seek(o); b=bytearray(f.read(4096)); s=struct.unpack_from('<I',b,216)[0]; cut=sum(struct.unpack('<%dI'%((4096-256)//4),b[256:]))
                    b[256+2*k:]=bytes(4096-256-2*k); 
                    if tail is not None: struct.pack_into('<H',b,256+2*(k-1),tail)
                    new=sum(struct.unpack('<%dH'%(2*(k//2)),b[256:256+4*(k//2)])[0::2])+65536*sum(struct.unpack('<%dH'%(2*(k//2)),b[256:256+4*(k//2)])[1::2])+(tail if count and k%2 else 0)
                    d=new-cut+k-n; struct.pack_into('<I',b,220,k); t=s+d
                    while t<0: t+=0xffffffff
                    struct.pack_into('<I',b,216,addsum(t,0)); f.seek(o); f.write(b)
        return m
    go('max_dev 5, last entry added',r1,g(5,0xffff,True)); go('max_dev 5, last entry not added',r1,g(5,0xffff,False)); go('max_dev 6',r1,g(6,0xffff,True)); go('max_dev 2',r1,g(2,None,True)); go('max_dev 1',r1,g(1,None,True)); q=go('max_dev 129',r1,g(129,0xffff,True)); print('after: max_dev',field(q[0],V,220,'I')); go('max_dev 1921',r1,E_([(220,'I',1921)]))
case('odd',odd)
def cond():
    for o in (9,10,16,2047): go('data_offset %d'%o,r1,E_([(128,'Q',o)]))
    dv=field(r1[0],V,128,'Q')
    for a in (8-dv,9-dv,-100000,8): go('feature 64, new offset %+d'%a,r1,lambda q:[edit(p,V,[(8,'I',FL(p)|64),(124,'i',a)]) for p in q])
    so=sbo(r10[0],'1.0')//512; print('1.0 sb at',so,'data size',field(r10[0],'1.0',136,'Q'),'byte 80',field(r10[0],'1.0',80,'Q'))
    go('1.0 byte 80 reaches over the superblock',r10,E_([(80,'Q',so+8)],'1.0'),'1.0'); go('1.0 byte 80 to the superblock',r10,E_([(80,'Q',so)],'1.0'),'1.0'); go('1.0 data_offset at the superblock',r10,E_([(128,'Q',so),(136,'Q',16)],'1.0'),'1.0'); go('1.0 data after the superblock, tiny',r10,E_([(128,'Q',so+8),(136,'Q',8),(80,'Q',8)],'1.0'),'1.0')
    b=base('--level=5 --chunk=16 '+BN,3)
    for f in (512|1024,512|2048,1024|2048,1024|1,512|1,512,1024): go('RAID5 feature %d'%f,b,lambda q:[edit(p,V,[(8,'I',FL(p)|f),(96,'I',8|(256<<16) if f&3072 else 8)]) for p in q])
    go('RAID5 n=1',b,E_([(92,'I',1)]),use=[0]); go('RAID5 n=2',b,E_([(92,'I',2)])); go('RAID4 with one missing',b,E_([(72,'i',4)]),use=[0,1]); go('RAID4 with two missing',b,E_([(72,'i',4)]),use=[0]); go('RAID5 n=0',b,E_([(92,'I',0)]))
    s=base('--level=6 --chunk=16 '+BN,4); go('RAID6 n=3',s,E_([(92,'I',3)])); go('RAID6 two missing',s,E_([]),use=[0,1]); go('RAID6 three missing',s,E_([]),use=[0])
    t=base('--level=10 --chunk=16 '+BN,2); go('RAID10 n=1',t,E_([(92,'I',1)])); go('RAID10 n=1 layout 1x1',t,E_([(92,'I',1),(76,'I',0x101)]),use=[0]); go('RAID0 n=1',base('--level=0 --chunk=16',2),E_([(92,'I',1)]),use=[0])
    go('RAID1 n=0',r1,E_([(92,'I',0)])); l=base('--level=linear',2); go('linear one missing',l,E_([]),use=[0]); go('linear n=1',l,E_([(92,'I',1)]),use=[0]); go('linear one with events -2',l,lambda q:edit(q[1],V,[(200,'Q',field(q[1],V,200,'Q')-2)])); go('linear one failed',l,E_([(258,'H',0xfffe)])); go('linear feature 2',l,lambda q:edit(q[1],V,[(8,'I',2),(152,'Q',100)]))
    z=base('--level=0 --chunk=16',2); go('RAID0 one missing',z,E_([]),use=[0]); go('RAID0 one failed',z,E_([(258,'H',0xfffe)])); go('RAID0 feature 2',z,lambda q:edit(q[1],V,[(8,'I',FL(q[1])|2),(152,'Q',100)]))
case('conditions',cond)
def clus():
    c=base('--level=1 '+BI,2); bo=(8+field(c[0],V,96,'i'))*512
    def g(ver,nodes,feat,name=b'cl'):
        def m(q):
            for p in q:
                if feat: edit(p,V,[(8,'I',FL(p)|256)])
                with open(p,'r+b') as f: f.seek(bo+4); f.write(struct.pack('<I',ver)); f.seek(bo+68); f.write(struct.pack('<I',nodes)+name.ljust(64,b'\0'))
        return m
    go('cluster: version 5, nodes 4, feature 256',c,g(5,4,1)); go('cluster: version 5, nodes 0, feature 256',c,g(5,0,1)); go('cluster: version 5, nodes 4, no feature',c,g(5,4,0)); go('cluster: version 4, nodes 4, feature 256',c,g(4,4,1)); go('cluster: version 4, nodes 4, no feature',c,g(4,4,0)); 
    fs=files([64*Mb]*2,'m'); ds=loops(fs); create(ds,'--metadata=1.2 --level=1 --bitmap=clustered --nodes=2 --home-cluster=cl',ok=False); [sh('mdadm -E %s'%ds[0],ok=False),sh('mdadm -X %s'%ds[0],ok=False)]; save('m-cluster',fs); stop(); unloop(ds)
    for bit in (13,14,15,16,20,31): go('feature bit %d'%bit,r1,E_([(8,'I',1<<bit)]))
    for o in (12,228,240,252): go('byte %d not zero'%o,r1,E_([(o,'I',1)]))
    for lv in (-4,-5,-6,2,3,7,35,45,99,100,1000): go('level %d'%lv,r1,E_([(72,'i',lv)]))
    for r in (0xfffc,0xff00,0xfefe,2,100): go('role %#x'%r,r1,E_([(258,'H',r)]))
    for major,minor in ((2,0),(1,3),(1,4)):
        ds=loops(copy(r1,'q')); md_node(); print('metadata_version',major,minor,wr(MD+'metadata_version','%d.%d'%(major,minor))); stop(); unloop(ds)
case('cluster and vendor shapes',clus)
