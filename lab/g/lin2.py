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

def f():
    q=go('max_dev 129 (one more, a spare entry)',r1,lambda q:[edit(p,V,[(220,'I',130),(256+2*128,'I',0xffffffff)]) for p in q]); print('after: max_dev',field(q[0],V,220,'I'))
    go('max_dev 1921',r1,E_([(220,'I',1921)]))
    ev=lambda p,d:edit(p,V,[(200,'Q',field(p,V,200,'Q')+d)])
    for n,a in (('linear','--level=linear'),('RAID0','--level=0 --chunk=16')):
        l=base(a,2)
        go(n+' one missing',l,E_([]),use=[0]); go(n+' one with events 1 behind',l,lambda q:ev(q[0],1)); go(n+' one with events 2 behind',l,lambda q:ev(q[0],2)); go(n+' one with events 9 behind',l,lambda q:ev(q[0],9)); go(n+' one failed',l,E_([(258,'H',0xfffe)])); go(n+' feature 2',l,lambda q:edit(q[1],V,[(8,'I',FL(q[1])|2),(152,'Q',100)])); go(n+' position 0',l,E_([(208,'Q',0)]))
case('one',f)
