# a member fails during a resync: what is equal on the others when the kernel says it is done
exec(open('/lib.py').read()); Mb=1<<20; V='1.2'; print(os.uname().release)
def spd(a,b): wr('/proc/sys/dev/raid/speed_limit_min',str(a),True); wr('/proc/sys/dev/raid/speed_limit_max',str(b),True)
def one(name,args,n,fail,after):
    def f():
        fs=files([12*Mb]*n,'b'); r=random.Random(n)
        for i,p in enumerate(fs):
            with open(p,'r+b') as g: g.seek(1<<20); g.write(b''.join(bytes([i+1])*4096 for _ in range((11*Mb)//4096)))
        ds=loops(fs); spd(500,1200); create(ds,'--metadata=1.2 --force --bitmap=none '+args); time.sleep(2.5); a=(rd(MD+'sync_completed'),rd(MD+'resync_start')); kmsg('F'); sh('mdadm /dev/md0 --fail '+ds[fail]); T=[]
        for k in range(12): T.append((rd(MD+'sync_action'),rd(MD+'sync_completed'),rd(MD+'resync_start'))); time.sleep(0.3)
        spd(100000,2000000); wait(60); time.sleep(.4); os.sync(); print('FS',name,'before',a,'after',T[:1],T[3:5],T[-1:],'end',rd(MD+'resync_start')); print(dmesg('F'))
        if after: stamps(list(pos4())[-64:],5); time.sleep(.5); os.sync()
        do=field(fs[0],V,128,'Q')*512; z=field(fs[0],V,80,'Q')*512; M=[open(p,'rb').read()[do:do+z] for p in fs]; lay=args
        if '10' in args.split()[0]: E=[(sum(M[a][o:o+4096]!=M[a+1][o:o+4096] for o in range(0,z//32768*32768,4096)),(a,a+1)) for a in range(0,n,2)]
        elif 'level=1' in args: E=[(sum(M[a][o:o+4096]!=M[b][o:o+4096] for o in range(0,z,4096)),(a,b)) for a in range(n) for b in range(a) if fail not in(a,b)]
        else: E='-'
        print('FS',name,'4K blocks that differ, of',z//4096,E,'pos on disk',hex(field(fs[(fail+1)%n],V,208,'Q')),'events',[field(p,V,200,'Q') for p in fs]); stop(); unloop(ds); R,ds=tries(name+' again',[p for i,p in enumerate(fs) if i!=fail],V,keep=True); 
        if not R['run']: wait(60); wr(MD+'sync_action','check',True); wait(60); print('FS',name,'started again: resync',R['resync_start'],R['sync_action'],'mismatch',rd(MD+'mismatch_cnt'))
        stop(); unloop(ds)
    case('fs '+name,f); [os.remove(p) for p in glob.glob('/w/b-*')]
for lv,a,n in (('r10','--level=10 --chunk=16',4),('r10-3','--level=10 --chunk=16 --layout=n3',6),('r1','--level=1',3),('r5','--level=5 --chunk=16',4),('r4','--level=4 --chunk=16',4),('r6','--level=6 --chunk=16',5)): one(lv,a,n,1,False)
one('r10-f2','--level=10 --chunk=16 --layout=f2',4,1,False)
