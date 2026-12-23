# partial parity log: writes that cover whole rows, and writes that cover more than one row in part
exec(open('/lib.py').read()); V='1.2'; Mb=1<<20
def dump(tag,fs):
    for i,p in enumerate(fs):
        f=open(p,'rb'); a=4096+field(p,V,96,'h')*512; z=field(p,V,98,'H')*512; q=0
        while q<z:
            f.seek(a+q); b=f.read(4096); k=struct.unpack_from('<I',b,528)[0]
            if not 0<k<=148 or b[:16]!=b'\xff'*16: break
            E=[struct.unpack_from('<QIIII',b,536+24*j) for j in range(k)]; print('PPL',tag,'member',i,'at',q//512,'generation',struct.unpack_from('<Q',b,520)[0],E[:12]); q+=4096+sum(e[1] for e in E)
def one(name,n,chunk):
    def f():
        fs=files([24*Mb]*n,'p'); ds=loops(fs); create(ds,'--metadata=1.2 --level=5 --chunk=%d --consistency-policy=ppl'%chunk); wait(60); P=pos4(); stamps(P,1); wr(MD+'safe_mode_delay','100'); row=(n-1)*chunk*2
        for tag,a,l in (('one row',row*3,row),('four rows',row*8,row*4),('half a chunk more than a row',row*16,row+chunk),('from the middle of a row',row*24+chunk,row*2)):
            d=Dio('/dev/md0',4*Mb); d.w(b''.join(stampb(s,2) for s in range(a,a+l,8)),a*512); os.fsync(d.fd); d.close(); s=snap(fs,'s'); print('WROTE',name,tag,a,l,'row',row); dump(name+' '+tag,s)
            stop(); u=loops(s); R=assemble(u,V); print('START',name,tag,R['run'],R.get('sync_action'),R.get('consistency_policy'))
            if not R['run']: print('READ',tally(readst(P))); wr(MD+'sync_action','check',True); wait(60); print('mismatch',rd(MD+'mismatch_cnt'))
            stop(); unloop(u); R=assemble(ds,V); print('BACK',R['run']); wr(MD+'safe_mode_delay','100')
        save('pf-'+name,s); stop(); unloop(ds)
    case('pplfull '+name,f); [os.remove(p) for p in glob.glob('/w/[a-z]-*') if os.path.isfile(p)]
one('n3c16',3,16); one('n4c64',4,64)
