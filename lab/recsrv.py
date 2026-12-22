#!/usr/bin/env python3
"""NBD server for several disks that records every write and flush in one total order.
usage: recsrv.py <dir> <size of each disk in bytes ...>    sockets: <dir>/n0 n1 ...
The last disk is the marker disk: what is written to it is recorded as text.
Marker "FAIL k": from then on writes to disk k return an error.  Marker "SLOW k": disk k gets extra delay.
record: <I seq> <B disk> <B type W/F/M/E> <Q offset> <I length> data"""
import asyncio,struct,sys,os,random
D=sys.argv[1]; S=[int(x) for x in sys.argv[2:]]; NB=len(S); F=[open('%s/d%d'%(D,i),'w+b') for i in range(NB)]
for f,s in zip(F,S): f.truncate(s)
log=open(D+'/log','wb'); seq=0; bad=set(); slow=set(); rnd=random.Random(1); keep=set()
def rec(d,t,o,b):
    global seq; log.write(struct.pack('<IBcQI',seq,d,t,o,len(b))+b); seq+=1
async def serve(i,r,w):
    w.write(b'NBDMAGICIHAVEOPT'+struct.pack('>H',3)); await r.readexactly(4); fl=1|4|8  # flags, flush, fua
    while 1:
        await r.readexactly(8); o,n=struct.unpack('>II',await r.readexactly(8)); d=await r.readexactly(n)
        rep=lambda t,b=b'': w.write(struct.pack('>QIII',0x3e889045565a9,o,t,len(b))+b)
        if o==1: w.write(struct.pack('>QH',S[i],fl)); break
        if o in(6,7):
            rep(3,struct.pack('>HQH',0,S[i],fl)); rep(1)
            if o==7: break
        elif o==2: rep(1); await w.drain(); w.close(); return
        else: rep(0x80000001)
    async def one(fg,t,h,o,n,b):
        e=0; x=b''
        if i<NB-1 and t in(1,3): await asyncio.sleep(rnd.random()*(0.006 if i in slow else 0.0012))
        if t==0: F[i].seek(o); x=F[i].read(n)
        elif t==1:
            if i==NB-1:
                m=b.rstrip(b'\0 ').decode(); rec(i,b'M',0,m.encode())
                if m.startswith('FAIL '): bad.add(int(m[5:]))
                if m.startswith('HEAL '): bad.discard(int(m[5:]))
                if m.startswith('SLOW '): slow.clear(); slow.add(int(m[5:]))
            elif i in bad: rec(i,b'E',o,b''); e=5
            else:
                F[i].seek(o); F[i].write(b); rec(i,b'W',o,b)
                if fg&1: rec(i,b'F',0,b'')
        elif t==3: rec(i,b'F',0,b'')
        else: e=22
        w.write(struct.pack('>IIQ',0x67446698,e,h)+x)
    while 1:
        try: m,fg,t,h,o,n=struct.unpack('>IHHQQI',await r.readexactly(28))
        except asyncio.IncompleteReadError: return
        if t==2: return
        b=await r.readexactly(n) if t==1 else b''
        k=asyncio.create_task(one(fg,t,h,o,n,b)); keep.add(k); k.add_done_callback(keep.discard)
async def main():
    for i in range(NB): await asyncio.start_unix_server(lambda r,w,i=i:serve(i,r,w),'%s/n%d'%(D,i),limit=1<<26)
    open(D+'/ready','w').write('1')
    while not os.path.exists(D+'/stop'): await asyncio.sleep(0.2)
    log.close()
asyncio.run(main())
