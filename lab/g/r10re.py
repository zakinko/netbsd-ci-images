# RAID10 with an ordinary bitmap: write while a member is away, add it back, look for places that were not brought up to date
exec(open('/lib.py').read()); Mb=1<<20; print(os.uname().release)
def one(lay,chunk,bmc,n=4,cnt=200,pause=0,sz=12*Mb):
    tag='%s chunk %dK bitmap %s n %d writes %d pause %s'%(lay,chunk,bmc,n,cnt,pause)
    def f():
        fs=files([sz]*n,'l'); ds=loops(fs); create(ds,'--metadata=1.2 --level=10 --chunk=%d --layout=%s --assume-clean --bitmap=internal %s'%(chunk,lay,'--bitmap-chunk='+bmc if bmc else '')); P=pos4(); stamps(P,1); time.sleep(1)
        sh('mdadm /dev/md0 --fail '+ds[1],quiet=True); r=random.Random(3); W=sorted(r.sample(list(P),cnt)); stamps(W,2); sh('mdadm /dev/md0 --remove '+ds[1],quiet=True); time.sleep(pause); os.sync()
        p=fs[0]; o=4096+field(p,'1.2',96,'i')*512
        with open(p,'rb') as g: g.seek(o); b=g.read(4096+512)
        cs=struct.unpack_from('<I',b,52)[0]//512; B=set(i for i in range(len(b)*8-2048) if b[256+i//8]>>(i%8)&1); miss=[s for s in W if s//cs not in B]
        kmsg('re'); sh('mdadm /dev/md0 --re-add '+ds[1],ok=False,quiet=True); time.sleep(.6); wait(60); a=readst(P); bad=[s for s in W if a[s]!=2]; wr(MD+'sync_action','check',True); wait(60); m=rd(MD+'mismatch_cnt'); stop(); unloop(ds)
        k=copy(fs[1:2]+([fs[2]] if n>2 else []),'c') ; ck=chunk*2
        d=[open(x,'rb') for x in fs]; do=field(fs[0],'1.2',128,'Q'); L=[]
        for q in range(0,sz//512-do,8):   # places on member 1 holding a stamp of version 1 for a sector in W
            d[1].seek((do+q)*512); x=d[1].read(32)
            if x[:1]==b'S' and int(x[17:31])==1 and int(x[1:16]) in set(W): L.append((q,int(x[1:16])))
        print('R10',tag,'| bitmap chunk sectors',cs,'bits set',len(B),'writes without a bit',len(miss),'| old when read',len(bad),'mismatch',m,'| old on member 1',len(L),L[:12],dmesg('re')[-2:],flush=True)
        if L: print('   rows',[(q//ck,'%d+%d'%(s//cs,s%cs)) for q,s in L][:40])
    case(tag,f); [os.remove(p) for p in glob.glob('/w/[lc]-*')]
for lay in ('n2','f2'):
    for chunk,bmc in ((16,'64K'),(16,'4K'),(16,'16K'),(64,'64K'),(64,'128K'),(64,'1M'),(512,'64K'),(512,'1M'),(512,'')): one(lay,chunk,bmc)
one('n2',16,'64K',pause=6); one('n2',16,'64K',cnt=10); one('n2',16,'64K',n=2); one('n3',16,'64K',n=3)
