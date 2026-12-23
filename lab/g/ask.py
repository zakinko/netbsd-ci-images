# single questions about odd states
exec(open('/lib.py').read()); Mb=1<<20; V='1.2'; BN='--bitmap=none'; print(os.uname().release)
src=open('/stale.py').read().split('def base(')[0]; exec(src.split('\n',2)[2])
T=lambda p,v=V:[hex(field(p,v,256+2*i,'H')) for i in range(6)]
S=lambda p,v=V:dict(num=field(p,v,160,'I'),feat=field(p,v,8,'I'),ev=field(p,v,200,'Q'),pos=field(p,v,208,'Q'),rec=field(p,v,152,'Q'),table=T(p,v))
def mk(args,n,v=V,opt='--assume-clean',ver=1,sz=8*Mb):
    fs=files([sz]*n,'b'); ds=loops(fs); create(ds,'--metadata=%s %s %s %s'%(v,args,opt,BN),ok=False); wait(60); P=list(pos4())[::4]; stamps(P,ver); time.sleep(.4); stop(); unloop(ds); return fs,P
def slow(on): wr('/proc/sys/dev/raid/speed_limit_min','500' if on else '100000',True); wr('/proc/sys/dev/raid/speed_limit_max','1200' if on else '2000000',True)
def spare():   # the update that starts a rebuild reached member 0 only
    b,P=mk('--level=1',2); old=copy(b,'o'); ds=loops(b[:1]); assemble(ds,V); stamps(P,2); time.sleep(.4); stop(); unloop(ds); X=ev(b[0],V); nn=field(b[1],V,160,'I')
    for lag in (0,1,2):
        q=copy([b[0],old[1]],'q'); edit(q[0],V,[(256+2*nn,'H',1)]); edit(q[1],V,[(200,'Q',X-lag),(256+2*nn,'H',0xffff)]); print([S(p) for p in q]); R,ds=tries('spare turned member, lag %d'%lag,q,V,keep=True); time.sleep(.3); wait(60); print('SPARE lag',lag,'degraded',rd(MD+'degraded'),'copied',wrs(ds[1]),tally(readst(P))); stop(); unloop(ds); u=loops(q[1:]); R=assemble(u,V); print('SPARE lag',lag,'member 1 alone',R['run'],tally(readst(P)) if not R['run'] else ''); stop(); unloop(u)
    # the same from an array at work: 1 of 2 members and a spare, every superblock write recorded
ON=open('/only').read().split(',') if os.path.exists('/only') else None; _c=case
def case(n,f): (ON is None or n in ON) and _c(n,f)
case('spare',spare)
def fail_in_sync():
    for lv,n in (('--level=5 --chunk=16',4),('--level=6 --chunk=16',5),('--level=1',3),('--level=10 --chunk=16',4),('--level=4 --chunk=16',4)):
        fs=files([12*Mb]*n,'b'); ds=loops(fs); slow(1); create(ds,'--metadata=1.2 --force %s %s'%(lv,BN)); time.sleep(3); a=rd(MD+'sync_completed'); sh('mdadm /dev/md0 --fail '+ds[1]); time.sleep(1.5); os.sync(); q=snap(fs,'s'); print('FAILSYNC',lv,a,'then',rd(MD+'resync_start'),rd(MD+'sync_action'),rd(MD+'array_state'),'on disk',S(q[0])); stamps([80],1); q=snap(fs,'s'); print('  after a write',S(q[0]),rd(MD+'array_state')); time.sleep(1); q=snap(fs,'s'); print('  later',S(q[0]),rd(MD+'array_state')); wr(MD+'sync_action','frozen'); stop(); print('  stopped',S(fs[0])); unloop(ds); slow(0); wr('/sys/module/raid456/parameters/start_dirty_degraded','0',True); R,_=tries('fail in sync '+lv,[fs[i] for i in range(n) if i!=1],V)
case('fail in resync',fail_in_sync); slow(0)
def checking():
    b,P=mk('--level=1',2,sz=24*Mb); ds=loops(b); assemble(ds,V); a=S(b[0]); slow(1)
    for act in ('check','repair'): wr(MD+'sync_action',act); time.sleep(1.5); os.sync(); q=snap(b,'s'); print('CHECKING',act,rd(MD+'sync_completed'),'before',a,'during',S(q[0])); wr(MD+'sync_action','idle'); time.sleep(.3)
    wr(MD+'sync_action','check'); time.sleep(1); stop(); print('CHECKING stopped in it',S(b[0])); unloop(ds); slow(0)
case('check',checking)
def ahead():   # member 1 holds an update that the others did not get, and is away
    b,P=mk('--level=1',2); wr('/sys/module/md_mod/parameters/start_ro','0',True); X=ev(b[0],V)
    for d in (1,2):
        for writes in (1,2,3):
            q=copy(b,'q'); edit(q[1],V,[(200,'Q',X+d),(208,'Q',0)]); u=loops(q[:1])
            for k in range(writes): R=assemble(u,V); stamps(P,2+k); time.sleep(.4); stop()
            unloop(u); print('AHEAD',d,'sessions',writes,[S(p) for p in q]); R,ds=tries('ahead %d, %d sessions'%(d,writes),q,V,keep=True); wait(60); print('AHEAD',d,writes,'degraded',rd(MD+'degraded'),'reads',tally(readst(P)),'want',1+writes); stop(); unloop(ds)
case('ahead',ahead)
def absent():
    b,P=mk('--level=1',3); u=loops([b[0],b[2]]); R=assemble(u,V); print('ABSENT started, nothing written',S(b[0])); stamps([80],2); time.sleep(.4); q=snap(b,'s'); print('ABSENT after a write',S(q[0]),S(q[1])); stop(); unloop(u); R,_=tries('absent comes back',b,V)
    b,P=mk('--level=1',3); u=loops(b); assemble(u,V); sh('mdadm /dev/md0 --fail '+u[1]); time.sleep(.3); q=snap(b,'s'); print('FAILED attached',S(q[0])); sh('mdadm /dev/md0 --remove '+u[1]); time.sleep(.3); q=snap(b,'s'); print('FAILED removed',S(q[0])); stop(); unloop(u)
case('absent',absent)
D90=lambda p:dict(n9=w90(p,9),state=w90(p,33),counts=[w90(p,i) for i in range(34,38)],ev=(ev(p,'0.90'),w90(p,41)),pos=hex(w90(p,43)),desc=[[w90(p,128+32*i+j) for j in range(5)] for i in range(6)],this=[w90(p,992+j) for j in range(5)])
def v90():
    b,P=mk('--level=5 --chunk=16',4,'0.90'); print('V90 fresh',D90(b[0])); u=loops(b); assemble(u,'0.90'); sh('mdadm /dev/md0 --fail '+u[1]); time.sleep(.4); q=snap(b,'s'); print('V90 failed, attached',D90(q[0])); stamps(P[:9],2); time.sleep(.4); q=snap(b,'s'); print('V90 and written',D90(q[0])); sh('mdadm /dev/md0 --remove '+u[1]); time.sleep(.4); q=snap(b,'s'); print('V90 removed',D90(q[0])); sh('mdadm /dev/md0 --add '+u[1]); time.sleep(.5); wait(60); time.sleep(.4); q=snap(b,'s'); print('V90 added again',D90(q[0])); stop(); unloop(u)
    b,P=mk('--level=5 --chunk=16',4,'0.90'); u=loops([b[0],b[2],b[3]]); assemble(u,'0.90'); stamps(P[:9],2); time.sleep(.4); stop(); print('V90 absent, written',D90(b[0])); unloop(u)
    # three members with two failed and attached, one spare
    fs=files([8*Mb]*5,'b'); ds=loops(fs); sh('yes | mdadm --create /dev/md0 --run --metadata=0.90 --uuid=%s --level=6 --chunk=16 --assume-clean %s --raid-devices=4 --spare-devices=1 %s'%(UU,BN,' '.join(ds))); wait(60); time.sleep(.3); q=snap(fs,'s'); print('V90 spare',D90(q[0])); wr(MD+'sync_action','frozen'); [sh('mdadm /dev/md0 --fail '+ds[i]) for i in (0,2)]; time.sleep(.5); q=snap(fs,'s'); print('V90 two failed, spare idle',D90(q[1])); stop(); unloop(ds)
    b,P=mk('--level=1',2,'0.90'); X=ev(b[0],'0.90')
    for nm,ch in (('not clean, 43 all ones, 41/42 equal',[(33,0),(41,X&0xffffffff),(43,0xffffffff)]),('not clean, 43 all ones, 41/42 zero',[(33,0),(41,0),(43,0xffffffff)]),('not clean, 43=1024, 41/42 equal',[(33,0),(41,X&0xffffffff),(43,1024)]),('clean, 43=1024',[(43,1024)])):
        q=copy(b,'q'); [e90(p,ch) for p in q]; wr(MD+'sync_action','frozen',True); R,ds=tries('0.90 '+nm,q,'0.90',keep=True); w=wrs(ds[1]); wait(60); print('V90POS',nm,'start',R['resync_start'],R['sync_action'],'written',wrs(ds[1]),D90(q[0])['state']); stop(); unloop(ds)
    # one behind, the reference says failed or removed
    ds=loops(b); assemble(ds,'0.90'); sh('mdadm /dev/md0 --fail '+ds[1]); time.sleep(.3); q=snap(b,'t'); stamps(P,2); time.sleep(.3); stop(); unloop(ds); print('V90LAG',[D90(p) for p in b]); X=ev(b[0],'0.90')
    q=copy(b,'q'); setev(q[1],'0.90',X-1); R,ds=tries('0.90 failed member one behind',q,'0.90',keep=True); print('V90LAG degraded',rd(MD+'degraded'),tally(readst(P))); stop(); unloop(ds)
case('0.90',v90)
def rebuilding_first():   # role 0 is half rebuilt, the array is not clean
    fs=files([12*Mb]*2,'b'); ds=loops(fs); create(ds,'--metadata=1.2 --level=1 --assume-clean '+BN); P=list(pos4())[::4]; stamps(P,1); sh('mdadm /dev/md0 --fail '+ds[0]); time.sleep(.3); sh('mdadm /dev/md0 --remove '+ds[0]); sh('mdadm --zero-superblock '+ds[0]); stamps(P,2); slow(1); sh('mdadm /dev/md0 --add '+ds[0]); time.sleep(3); wr(MD+'sync_action','frozen'); time.sleep(.3); stop(); unloop(ds); slow(0); print('REB0',[S(p) for p in fs])
    q=copy(fs,'q'); [edit(p,V,[(208,'Q',0)]) for p in q]
    for ro in ('readonly','read-auto','active'):
        u=loops(copy(q,'r')); kmsg('reb '+ro); R=assemble(u,V,ro); t=readst(P); print('REB0',ro,json.dumps(R),tally(t)); print(dmesg('reb '+ro)[-5:]); stop(); unloop(u)
case('role 0 rebuilding',rebuilding_first)
def wm():      # not in sync, role 0 write-mostly: who is read, who wins
    b,P=mk('--level=1',3)
    with open(b[0],'r+b') as f: pass
    dof=field(b[0],V,128,'Q')*512
    for k,p in enumerate(b):
        with open(p,'r+b') as f:
            for s in P: f.seek(dof+s*512); f.write(stampb(s,10+k))
    for flags in ((0,0,0),(1,0,0),(1,1,0),(1,1,1)):
        q=copy(b,'q'); [edit(p,V,[(208,'Q',0),(184,'B',x)]) for p,x in zip(q,flags)]; u=loops(copy(q,'r')); R=assemble(u,V,'readonly'); a=tally(readst(P)); stop(); unloop(u); u=loops(q); R=assemble(u,V); wait(60); print('WM',flags,'read before resync',a,'after',tally(readst(P))); stop(); unloop(u)
case('write-mostly',wm)
def edges():
    for lv in ('--level=0 --chunk=16','--level=linear'):
        fs=files([8*Mb]*2,'b'); ds=loops(fs); create(ds,'--metadata=1.2 '+lv); P=list(pos4())[::4]; stamps(P,1); stop(); unloop(ds)
        for z in (8,4096,1<<40): q=copy(fs,'q'); [edit(p,V,[(80,'Q',z)]) for p in q]; R,ds=tries('%s byte 80 = %d'%(lv,z),q,V,keep=True); print('EDGE',R['sectors'],tally(readst(P)) if not R['run'] else ''); stop(); unloop(ds)
        q=copy(fs,'q'); [edit(p,V,[(136,'Q',24)]) for p in q[1:]]; tries('%s member of 24 sectors, chunk 32'%lv,q,V)
    b,P=mk('--level=5 --chunk=16',3)
    for z in (0,8,31,32): q=copy(b,'q'); [edit(p,V,[(80,'Q',z)]) for p in q]; tries('RAID5 byte 80 = %d'%z,q,V)
    b,P=mk('--level=1',2)
    for z in (0,1,7,8,9): q=copy(b,'q'); [edit(p,V,[(80,'Q',z)]) for p in q]; tries('RAID1 byte 80 = %d'%z,q,V)
    for ln,off in ((0,16),(8,0),(0,0),(9,16),(65535,16)): q=copy(b,'q'); [edit(p,V,[(8,'I',field(p,V,8,'I')|8),(186,'H',ln),(188,'i',off)]) for p in q]; R,ds=tries('feature 8, log length %d offset %d'%(ln,off),q,V); print('EDGE log',[(field(p,V,8,'I'),field(p,V,186,'H'),field(p,V,188,'i')) for p in q])
    # different max_dev on the members; the tail entries hold 0xffff, so the sum changes by the count and the entries
    def md_(p,k):
        n=field(p,V,220,'I')
        for i in range(k,n) if k<n else (): edit(p,V,[(256+2*i,'H',0)])
        edit(p,V,[(220,'I',k)])
    for a,c in ((128,64),(64,128),(2,128),(128,2),(1,128),(128,1)):
        q=copy(b,'q'); md_(q[0],a); md_(q[1],c); print('EDGE max_dev',a,c,[S(p)['table'] for p in q]); R,ds=tries('max_dev %d and %d'%(a,c),q,V,keep=True); stamps([80],3) if not R['run'] else 0; time.sleep(.4); stop(); unloop(ds); print('EDGE max_dev after',[field(p,V,220,'I') for p in q],[S(p)['table'] for p in q])
    # equal counts, different tables
    X=ev(b[0],V); n1=field(b[1],V,160,'I'); n0=field(b[0],V,160,'I')
    q=copy(b,'q'); edit(q[0],V,[(256+2*n1,'H',0xfffe)]); tries('member 0 calls member 1 failed, same count',q,V); q=copy(b,'q'); edit(q[1],V,[(256+2*n0,'H',0xfffe)]); tries('member 1 calls member 0 failed, same count',q,V)
case('edges',edges)
