exec(open('/lib.py').read()); M8=8<<20; BI='--bitmap=internal --bitmap-chunk=64K'; BN='--bitmap=none'
def go(name,ver,args,n,opt,sz=M8,rest=True):
    def f():
        fs=files([sz]*n,'k'); ds=[]
        for i,p in enumerate(fs): ds+=loops([p],opt[i] if isinstance(opt,list) else opt)
        with Trace() as t: create(ds,'--metadata=%s %s'%(ver,args),ok=False); wait(60)
        if rd(MD+'array_state') in('clear','inactive'): unloop(ds); return
        print('LBS',name,rd('/sys/block/md0/queue/logical_block_size'),rd('/sys/block/md0/queue/physical_block_size'),rd(MD+'logical_block_size'),'size',rd('/sys/block/md0/size'))
        with Trace() as t2: stamps(pos4(),1); time.sleep(1)
        L=[l for l in t2.t if 'issue' in l and ' + ' in l]; dev=rd('/sys/block/%s/dev'%ds[0][5:]).replace(':',','); L=[l for l in L if l.split()[1]==dev]
        print('WRITES to member 0 below the data and flushes:'); [print('  ',l) for l in L[:4]+L[-12:]]
        for d in ds: sh('mdadm -E %s | grep -iE "block|version|offset|size|checksum|bitmap"'%d,ok=False)
        wr(MD+'safe_mode_delay','100'); stamps([0,800],2); os.sync(); save('k-'+name+'-dirty',fs)
        if rest and '-r1' in name:
            sh('mdadm /dev/md0 --fail %s'%ds[1]); stamps([160],3); sh('mdadm /dev/md0 --remove %s'%ds[1]); sh('mdadm /dev/md0 --re-add %s'%ds[1],ok=False); wait(60)
        stop(); save('k-'+name,fs); unloop(ds); R,ds=tries('k-'+name+'-as512',fs,ver,keep=True)
        if not R['run']: print('READ as512',tally(readst(pos4())))
        stop(); unloop(ds)
        if opt!='-b 4096': return
        R,ds=tries('k-'+name+'-as4096',fs,ver,opt='-b 4096',keep=True)
        if not R['run']: print('READ as4096',tally(readst(pos4())))
        stop(); unloop(ds)
    case(name,f); [os.remove(p) for p in glob.glob('/w/k-*')]
for v in('0.90','1.0','1.1','1.2'): go('v%s-r1-bm'%v,v,'--level=1 '+BI,2,'-b 4096')
go('v1.2-r5-bm','1.2','--level=5 --chunk=16 '+BI,3,'-b 4096'); go('v1.2-r6','1.2','--level=6 --chunk=16 '+BN,4,'-b 4096'); go('v1.2-r10','1.2','--level=10 --chunk=16 '+BI,4,'-b 4096'); go('v1.2-r0','1.2','--level=0 --chunk=16',2,'-b 4096'); go('v1.2-lin','1.2','--level=linear',2,'-b 4096')
go('v1.2-r1-mix','1.2','--level=1 '+BI,2,['','-b 4096']); go('v1.2-r1-mix2','1.2','--level=1 '+BI,2,['-b 4096','']); go('v1.2-r1-2048','1.2','--level=1 '+BI,2,'-b 2048',rest=False); go('v1.0-r1-odd','1.0','--level=1 '+BN,2,'-b 512',M8+5*512,rest=False)
go('v1.2-r1-512','1.2','--level=1 '+BI,2,'',rest=False)
def later():   # arrays made on 512 byte members, moved to 4096 byte ones
    for v,a,n in(('1.2','--level=1 '+BI,2),('1.2','--level=5 --chunk=16 '+BI,3),('1.2','--level=0 --chunk=16',2),('0.90','--level=1 '+BN,2)):
        fs=files([M8]*n,'k'); ds=loops(fs); create(ds,'--metadata=%s %s'%(v,a)); wait(60); stamps(pos4(),1); stop(); unloop(ds)
        for x in fs: print('byte 224',field(x,v,224,'I') if v!='0.90' else '-')
        R,ds=tries('512to4096 %s %s'%(v,a),fs,v,opt='-b 4096',keep=True); print('lbs',rd('/sys/block/md0/queue/logical_block_size'),rd(MD+'logical_block_size'))
        if not R['run']: print('READ',tally(readst(pos4())))
        stop(); unloop(ds)
case('later',later)
def bbl():     # write errors on 4096 byte members with a log
    fs=files([M8]*2,'k'); ds=loops(fs,'-b 4096'); n=M8//512
    sh("printf '0 6000 linear %s 0\\n6000 16 error\\n6016 %d linear %s 6016\\n' | dmsetup create e0"%(ds[1],n-6016,ds[1]),ok=False)
    fs2=['/dev/mapper/e0']; sh('dmsetup mknodes; ls -l /dev/mapper',ok=False); create([ds[0],os.path.realpath('/dev/mapper/e0') if os.path.exists('/dev/mapper/e0') else '/dev/dm-0'],'--metadata=1.2 --level=1 --assume-clean '+BN); stamps(pos4(),1); print(rd(MD+'dev-dm-0/bad_blocks'),rd(MD+'dev-dm-0/state')); stop(); sh('dmsetup remove e0',ok=False); save('k-bbl',fs); unloop(ds)
case('bbl',bbl)
