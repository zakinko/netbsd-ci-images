exec(open('/lib.py').read()); M8=4<<20; BI='--bitmap=internal --bitmap-chunk=64K'; BN='--bitmap=none'; V='1.2'
# near and far together: made as near 2, then the layout word is changed
def lay(name,word,n,size=None):
    def f():
        fs=files([M8]*n,'r'); ds=loops(fs); create(ds,'--metadata=1.2 --level=10 --chunk=16 --layout=n2 --assume-clean '+BN); stop(); unloop(ds)
        for p in fs: edit(p,V,[(76,'I',word)])
        R,ds=tries('lay-'+name,fs,V,keep=True)
        if not R['run']:
            P=pos4(); print('SIZE',name,len(P)*8,rd('/proc/mdstat').replace('\n',' | ')); stamps(P,1); print(tally(readst(P))); stop(); save('lay-%s-%d'%(name,n),fs)
            for miss in ([0,1],[0,2],[1,3],[0,1,2],[1,2,3]):
                if n-len(miss)<1: continue
                stop(); keep=[d for i,d in enumerate(ds) if i not in miss]; R=assemble(keep,V); print('MISSING',name,miss,R['run'],R['degraded'],tally(readst(P[:400])) if not R['run'] else '')
        stop(); unloop(ds)
    case('lay-'+name+' n=%d'%n,f); [os.remove(p) for p in glob.glob('/w/r-*')]
for n in(4,5,6,7): lay('n2f2',0x202,n); lay('n2o2',0x10202,n); lay('n2f2s2',0x40202,n); lay('n2o2s2',0x50202,n)
for n in(6,7): lay('n3f2',0x203,n); lay('n2f3',0x302,n); lay('n3o2',0x10203,n); lay('n2o3',0x10302,n); lay('n2f3s2',0x40302,n)
lay('n2f2s1',0x20202,8); lay('n2f3bad',0x302,5); lay('n1f1',0x101,4)
# unit of the resync position, what a resync touches first, progress on disk
def unit(name,args,n):
    def f():
        fs=files([12<<20]*n,'r'); ds=loops(fs); create(ds,'--metadata=1.2 %s --assume-clean '%args+BN); stamps(pos4(),1); stop(); unloop(ds)
        dsz=field(fs[0],V,80,'Q'); do=field(fs[0],V,128,'Q')
        for P in (dsz//2//32*32,dsz//32*32+640):
            for i,p in enumerate(fs):        # the copies on each member get their own version number
                edit(p,V,[(208,'Q',P)])
                with open(p,'r+b') as g:
                    for a in range(0,dsz,8):
                        g.seek((do+a)*512); b=g.read(32)
                        if b[:1]==b'S': g.seek((do+a)*512); g.write(b''.join([(b[:17]+b'%014d\n'%(100+i))]*128))
            q=copy(fs,'q'); ds=loops(q); wr('/proc/sys/dev/raid/speed_limit_max','1'); wr('/proc/sys/dev/raid/speed_limit_min','0')
            kmsg('u'); wr('/sys/module/md_mod/parameters/start_ro','1',True); R=assemble(ds,V); print('UNIT',name,'position',P,'member sectors',dsz,'array',R['sectors'],json.dumps(R),dmesg('u')[:6])
            Q=pos4(); r=[readst(Q) for _ in range(3)]
            def runs(x):
                o=[]
                for s in Q:
                    if not o or o[-1][1]!=x[s]: o.append([s,x[s],0])
                    o[-1][2]+=1
                return o
            print(' frozen, one reader: versions by array sector',[tuple(z) for z in runs(r[0])][:40],'repeat equal',r[0]==r[1]==r[2])
            res=[]; ths=[threading.Thread(target=lambda:res.append(readst(random.sample(list(Q),len(Q))))) for _ in range(8)]; [t.start() for t in ths]; [t.join() for t in ths]
            dis=[s for s in Q if len(set(x[s] for x in res))>1]; print(' eight readers: positions where answers differ',len(dis),'lowest',min(dis) if dis else None,'highest',max(dis) if dis else None)
            wr('/proc/sys/dev/raid/speed_limit_max','2000000'); wr('/proc/sys/dev/raid/speed_limit_min','2000000'); wr('/sys/module/md_mod/parameters/start_ro','0',True); wr(MD+'array_state','active',True); wait(120); a=readst(Q); print(' after resync',[tuple(z) for z in runs(a)][:40]); stop()
            left=[]
            for i,p in enumerate(q):
                with open(p,'rb') as g:
                    c={}
                    for x in range(0,dsz,8):
                        g.seek((do+x)*512); b=g.read(32)
                        if b[:1]==b'S': k=int(b[17:31]); c.setdefault(k,[]).append(x)
                left.append({k:(len(v),v[0],v[-1]) for k,v in c.items()})
            print(' on the members: version (count, first, last member sector)',left); unloop(ds)
    case('unit '+name,f); [os.remove(p) for p in glob.glob('/w/[rq]-*')]
unit('r1','--level=1',2); unit('r1-3','--level=1',3); unit('n2','--level=10 --chunk=16 --layout=n2',4); unit('n2-3','--level=10 --chunk=16 --layout=n2',3); unit('f2','--level=10 --chunk=16 --layout=f2',4); unit('o2','--level=10 --chunk=16 --layout=o2',4); unit('n3','--level=10 --chunk=16 --layout=n3',4)
