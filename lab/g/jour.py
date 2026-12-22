exec(open('/lib.py').read()); V='1.2'; Mb=1<<20; BN='--bitmap=none'
def ra(tag,R):
    if R['run']: return
    a=readst(P); print('READ',tag,tally(a),'policy',rd(MD+'consistency_policy'),'state',rd(MD+'array_state')); return a
def nofeat(fs,mask,role=False):
    for p in fs: edit(p,V,[(8,'I',field(p,V,8,'I')&~mask)])
def journal(name,args,n):
    def f():
        global P
        fs=files([24*Mb]*(n+1),'j'); ds=loops(fs); create(ds[:n],'--metadata=1.2 %s'%args,'--write-journal=%s'%ds[n]); wait(60); P=pos4(); stamps(P,1); [sh('mdadm -E '+d) for d in (ds[0],ds[n])]; sh('ls '+MD); print('mode',rd(MD+'journal_mode')); stop(); save('j-%s-clean'%name,fs); c=copy(fs,'c')
        R=assemble(ds,V); print(R); wr(MD+'journal_mode','write-back'); print('mode',rd(MD+'journal_mode')); W=[P[i] for i in range(0,len(P),37)][:60]
        stamps(W,2); stamps(W[:10],3); snap(fs,'s'); s=['/w/s-%d'%i for i in range(n+1)]; save('j-%s-back'%name,s); print('cached',rd(MD+'r5c_cached_partial_stripes')); stop(); unloop(ds)
        def t(tag,mod=None,use=None,after=None,src=s,sv=False,extra=None):
            q=copy(src,'q'); 
            if mod: mod(q)
            u=[q[i] for i in (use if use is not None else range(n+1))]; R,ds=tries('%s %s'%(name,tag),u,V,keep=True); r=ra(tag,R)
            if after and not R['run']: after()
            if not R['run'] and rd(MD+'array_state') not in('readonly','read-auto'): wr(MD+'sync_action','check',True); wait(60); print('mismatch',rd(MD+'mismatch_cnt'))
            stop(); unloop(ds)
            if sv: save('j-%s-%s'%(name,sv),u)
            return q
        t('all members',sv='replayed'); t('without the journal device',use=range(n),after=lambda:print('write',wr(MD+'array_state','active'),rd(MD+'array_state')))
        t('dirty: feature taken away, no journal device',mod=lambda q:nofeat(q[:n],512),use=range(n)); t('clean: feature taken away, no journal device',src=c,mod=lambda q:nofeat(q[:n],512),use=range(n),after=lambda:stamps(P[:50],7)); t('feature taken away on all, journal device given',mod=lambda q:nofeat(q,512))
        t('clean: with journal',src=c); t('one member missing',use=[0]+list(range(2,n+1)),sv='degraded')
        # an implementation that did not know the journal writes to the members, then the array goes back to linux
        q=copy(s,'x'); nofeat(q[:n],512); R,ds=tries('%s written without the journal'%name,q[:n],V,keep=True); 
        if not R['run']: stamps(W[:20],9); stamps(range(4000,4080,8),9); wait(60)
        stop(); unloop(ds)
        for p in q[:n]: edit(p,V,[(8,'I',field(p,V,8,'I')|512)])
        print('events',[field(p,V,200,'Q') for p in q]); R,ds=tries('%s back to linux, events as they are'%name,copy(q,'y'),V,keep=True); ra('back1',R); stop(); unloop(ds)
        for p in q: edit(p,V,[(200,'Q',field(q[0],V,200,'Q'))])
        R,ds=tries('%s back to linux, events made equal'%name,q,V,keep=True); r=ra('back2',R)
        if r: print('lost newer data at',[x for x in W[:20] if r[x]!=9])
        stop(); unloop(ds)
        # damage in the log
        jo=field(s[n],V,128,'Q')*512; cp=field(s[n],V,152,'Q'); 
        b=open(s[n],'rb').read(); ring=b[jo:]; M=[o for o in range(0,len(ring)-4096,4096) if ring[o:o+4]==bytes.fromhex('09c53364')]; print('journal data offset',jo,'checkpoint sector',cp,'meta blocks at',[(o//512,struct.unpack_from('<QQ',ring,o+16),struct.unpack_from('<I',ring,o+12)[0]) for o in M][:80])
        L=sorted([(struct.unpack_from('<Q',ring,o+16)[0],o) for o in M if struct.unpack_from('<Q',ring,o+24)[0]==o//512]); 
        cur=[x for x in L if x[1]>=cp*512]; 
        def dmg(off):
            def g(q):
                with open(q[n],'r+b') as f: f.seek(jo+off); x=f.read(1); f.seek(jo+off); f.write(bytes([x[0]^255]))
            return g
        k=len(cur)//2; print('damage at',cur[k],'of',len(cur)); t('data block of a middle entry damaged',mod=dmg(cur[k][1]+4096)); t('meta block of a middle entry damaged',mod=dmg(cur[k][1]+32)); t('checkpoint block damaged',mod=dmg(cp*512+32)); t('checkpoint position wrong',mod=lambda q:edit(q[n],V,[(152,'Q',cp+8)])); t('journal cleared',mod=lambda q:open(q[n],'r+b').seek(jo) is None or [f.write(bytes(4096*64)) for f in [open(q[n],'r+b')] if f.seek(jo) or 1])
        t('journal has lower events by 2',mod=lambda q:edit(q[n],V,[(200,'Q',field(q[n],V,200,'Q')-2)])); t('journal has lower events by 1',mod=lambda q:edit(q[n],V,[(200,'Q',field(q[n],V,200,'Q')-1)]))
    case('journal '+name,f); [os.remove(p) for p in glob.glob('/w/[a-z]-*') if os.path.isfile(p)]
journal('r5','--level=5 --chunk=16',3); journal('r6','--level=6 --chunk=16',4)
def ppl(name,args,n,small=False,sz=24*Mb):
    def f():
        global P
        fs=files([sz]*n,'p'); ds=loops(fs); create(ds,'--metadata=1.2 %s --consistency-policy=ppl'%args); wait(60); P=pos4(); stamps(P,1); sh('mdadm -E '+ds[0]); stop()
        if small:
            for p in fs: edit(p,V,[(98,'H',small)])
            R=assemble(ds,V); print('small',R['run']); stop()
        for p in fs: print('feature %x offset %d size %d data %d'%(field(p,V,8,'I'),field(p,V,96,'h'),field(p,V,98,'H'),field(p,V,128,'Q')))
        save('p-%s-clean'%name,fs); c=copy(fs,'c'); R=assemble(ds,V); wr(MD+'safe_mode_delay','100'); W=[P[i] for i in range(0,len(P),37)][:60]
        stamps(W,2); snap(fs,'s'); s=['/w/s-%d'%i for i in range(n)]; save('p-%s-dirty'%name,s); print('policy',rd(MD+'consistency_policy')); stop(); unloop(ds)
        def t(tag,src=s,mod=None,use=None,wr_=False):
            q=copy(src,'q')
            if mod: mod(q)
            u=[q[i] for i in (use or range(n))]; R,ds=tries('%s %s'%(name,tag),u,V,keep=True); ra(tag,R)
            if not R['run']:
                wait(60)
                if wr_: stamps(P[:50],7)
                wr(MD+'sync_action','check',True); wait(60); print('mismatch',rd(MD+'mismatch_cnt'))
            stop(); unloop(ds); print('  after: feature %x byte 96 %d size %d'%(field(u[0],V,8,'I'),field(u[0],V,96,'h'),field(u[0],V,98,'H')))
        t('dirty, all members'); t('dirty, one missing',use=[0]+list(range(2,n))); F=1024|2048
        t('clean, feature taken away, byte 96 kept',src=c,mod=lambda q:nofeat(q,F),wr_=True); t('clean, feature taken away, byte 96 zero',src=c,mod=lambda q:[nofeat(q,F)]+[edit(p,V,[(96,'I',0)]) for p in q],wr_=True)
        t('dirty, feature taken away, byte 96 zero',mod=lambda q:[nofeat(q,F)]+[edit(p,V,[(96,'I',0)]) for p in q]); t('dirty, one missing, feature taken away',mod=lambda q:nofeat(q,F),use=[0]+list(range(2,n)))
        t('dirty, feature gone on one member only',mod=lambda q:nofeat(q[1:2],F))
        def cut(q):   # parity destroyed under the last logged stripes, header damaged
            for p in q[:1]:
                with open(p,'r+b') as g: g.seek(4096+field(p,V,96,'h')*512+520); g.write(b'\xff')
        t('dirty, one header damaged',mod=cut)
    case('ppl '+name,f); [os.remove(p) for p in glob.glob('/w/[a-z]-*') if os.path.isfile(p)]
ppl('r5','--level=5 --chunk=16',3); ppl('r5-64k','--level=5 --chunk=64 --layout=ra',4); ppl('r5-single','--level=5 --chunk=16',3,small=256)
