exec(open('/lib.py').read()); V='1.2'; Mb=1<<20; from collections import Counter
def bm(p,k=8192):
    with open(p,'rb') as f: f.seek((8+field(p,V,96,'i'))*512); return f.read(k)
def show(tag,fs):
    for i,p in enumerate(fs):
        b=bm(p); st=b[1024:]; r=[]
        for x in st:
            if r and r[-1][0]==x: r[-1][1]+=1
            else: r.append([x,1])
        h=dict(ver=struct.unpack_from('<I',b,4)[0],events=struct.unpack_from('<Q',b,24)[0],cleared=struct.unpack_from('<Q',b,32)[0],sync=struct.unpack_from('<Q',b,40)[0],state=hex(struct.unpack_from('<I',b,48)[0]),chunk=struct.unpack_from('<I',b,52)[0],sleep=struct.unpack_from('<I',b,56)[0],wb=struct.unpack_from('<I',b,60)[0],res=struct.unpack_from('<I',b,64)[0])
        print('LLB',tag,i,json.dumps(h),'sb events',field(p,V,200,'Q'),'resync',hex(field(p,V,208,'Q')),'states',[tuple(x) for x in r][:24],'zero 256-1023',not any(b[256:1024]),flush=True)
def live():
    for x in ('bits','metadata','daemon_sleep','barrier_idle'): print('  ',x,rd(MD+'llbitmap/'+x).replace('\n',' | '))
def one(name,args,n,sz=12*Mb,assume=False):
    def f():
        fs=files([sz]*n,'l'); ds=loops(fs); create(ds,'--metadata=1.2 %s --bitmap=lockless %s'%(args,'--assume-clean' if assume else '')); show(name+' created',fs); sh('mdadm -E '+ds[0]); sh('mdadm -X '+ds[0],ok=False); sh('ls %sllbitmap'%MD,ok=False); live(); wait(60); show(name+' idle',fs)
        stamps([0,128*3+8,128*10],1); show(name+' three writes',fs); live(); wait(60); show(name+' after lazy sync',fs)
        wr(MD+'llbitmap/daemon_sleep','1'); wr(MD+'llbitmap/barrier_idle','1'); time.sleep(5); show(name+' after the daemon',fs); live()
        P=pos4(); print('unwritten reads',tally(readst(P[:64])))
        stamps([128*10,128*20],2); s=snap(fs,'s'); show(name+' dirty',s); save('l-%s-dirty'%name,s); stop(); show(name+' stopped',fs); save('l-%s-clean'%name,fs)
        unloop(ds); 
        def t(tag,mod=None,use=None,after=None,src=s):
            q=copy(src,'q'); mod and mod(q); u=[q[i] for i in (use or range(n))]; R,ds=tries('%s %s'%(name,tag),u,V,keep=True)
            if not R['run']:
                time.sleep(0.3); show(name+' '+tag+' just assembled',u); wait(60); 
                if after: after(ds,u)
                live(); wr(MD+'sync_action','check',True); wait(60); print('mismatch',rd(MD+'mismatch_cnt')); stop(); show(name+' '+tag+' end',u)
            stop(); unloop(ds)
        def sb(off,c,v): 
            def g(q):
                for p in q:
                    with open(p,'r+b') as f: f.seek((8+field(p,V,96,'i'))*512+off); f.write(struct.pack('<'+c,v))
            return g
        t('dirty reassembled'); t('clean reassembled',src=fs); t('events of the bitmap lower',mod=sb(24,'Q',1)); t('clean, events lower',mod=sb(24,'Q',1),src=fs); t('feature 1 removed, dirty',mod=lambda q:[edit(p,V,[(8,'I',field(p,V,8,'I')&~1)]) for p in q])
        t('first use bit set',mod=sb(48,'I',8)); t('first use and clean bits',mod=sb(48,'I',24)); t('one missing',use=range(1,n),after=lambda d,u:(stamps([128*30],3),show(name+' degraded write',u)))
        def rea(d,u):
            sh('mdadm /dev/md0 --fail '+d[1]); stamps([128*40,128*41],4); show(name+' failed member',u); sh('mdadm /dev/md0 --remove '+d[1]); sh('mdadm /dev/md0 --re-add '+d[1],ok=False); wait(60); show(name+' returned',u); time.sleep(3); show(name+' returned, later',u)
        t('fail and return',src=fs,after=rea)
        if '5' in name: t('proactive',src=fs,after=lambda d,u:(wr(MD+'llbitmap/proactive_sync','1'),time.sleep(0.5),show(name+' proactive',u),wait(60),show(name+' proactive done',u)))
        t('discard',src=fs,after=lambda d,u:(sh('blkdiscard -o 0 -l 1048576 /dev/md0',ok=False),show(name+' discarded',u)))
        t('byte state 200',src=fs,mod=lambda q:[(lambda f:(f.seek((8+field(p,V,96,'i'))*512+1024+5),f.write(b'\xc8'),f.close()))(open(p,'r+b')) for p in q])
    case(name,f); [os.remove(p) for p in glob.glob('/w/[a-z]-*') if os.path.isfile(p)]
one('r1','--level=1',2); one('r1-ac','--level=1',2,assume=True); one('r5','--level=5 --chunk=16',3); one('r5-ac','--level=5 --chunk=16',3,assume=True); one('r6','--level=6 --chunk=16',4); one('r10','--level=10 --chunk=16 --layout=f2',4)
def big():
    for z in (4<<30,20<<30,600<<30,3<<40):
        fs=files([z]*2,'l'); ds=loops(fs); create(ds,'--metadata=1.2 --level=1 --bitmap=lockless'); n=int(rd('/sys/block/md0/size')); show('size %d'%z,fs); stamps([n//8*8-8,n//2//8*8],1); print(rd(MD+'llbitmap/bits').replace('\n',' | ')); stop(); print('byte 96',field(fs[0],V,96,'i'),'data',field(fs[0],V,128,'Q'),'component',field(fs[0],V,80,'Q'))
        b=bm(fs[0],1<<20)[1024:]; print('nonzero states at',[(i,x) for i,x in enumerate(b) if x][:3],[(i,x) for i,x in enumerate(b) if x][-3:]); unloop(ds); [os.remove(p) for p in fs]
case('big',big)
def order():    # which write goes first: the state byte or the data
    fs=files([12*Mb]*2,'l'); ds=loops(fs); create(ds,'--metadata=1.2 --level=1 --bitmap=lockless'); time.sleep(1)
    with Trace() as t: stamps([128*7],1); time.sleep(1)
    print('ORDER'); [print('  ',l) for l in t.t]; print('data',field(fs[0],V,128,'Q')); stop(); unloop(ds)
case('order',order)
