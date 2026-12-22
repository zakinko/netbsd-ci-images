# phase 2: build the members as they were at chosen points of the log, let Linux assemble them, compare
import base64
exec(open('/lib.py').read())
C=json.load(open(__import__('glob').glob('/*.json')[0])); L=[]; nd=C['disks']; ver=C['ver']
with open('/dev/vda','rb',buffering=1<<20) as f:
    N=int(f.read(16)); p=0
    while p<N: h=f.read(18); s,d,t,o,l=struct.unpack('<IBcQI',h); L.append((s,d,t,o,f.read(l))); p+=18+l
S=C['size']; base=[bytearray(S) for _ in range(nd)]
i0=[k for k,x in enumerate(L) if x[2]==b'M' and x[4]==b'START'][0]; ie=len(L)
for x in L[:i0]:
    if x[2]==b'W': base[x[1]][x[3]:x[3]+len(x[4])]=x[4]
lo,hi=C['meta']   # metadata is below lo or from hi on
meta=[k for k in range(i0,ie) if L[k][2]==b'W' and (L[k][3]<lo or L[k][3]>=hi)]
ev=[k for k in range(i0,ie) if L[k][2]==b'M' and L[k][4][:5] in(b'EVENT',b'FAIL ',b'STOP',b'END')]
rnd=random.Random(7); NC=C.get('cuts',160); ms=set(meta); pick=set()
for e in ev: pick|=set([k for k in range(e,min(e+500,ie)) if k in ms or k-1 in ms][:36])
mm=[k+1 for k in meta]; rnd.shuffle(mm); pick|=set(mm[:NC//2]); al=list(range(i0+1,ie)); rnd.shuffle(al); pick|=set(al[:NC//2]); pick=list(pick); rnd.shuffle(pick)
print(len(L),'records, after start',ie-i0,'metadata writes',len(meta),'events',[(k-i0,L[k][4].decode()) for k in ev],'cuts',len(pick))
J=open(OUT+'/cuts.jsonl','w'); fn=['/w/m%d'%i for i in range(nd)]
def members(k,mode):
    """state at cut k. all: every write arrived. lost: what was not flushed on its member is lost. some: a random part of that is lost"""
    im=[bytearray(b) for b in base]; pend=[[] for _ in range(nd)]; r=random.Random(k)
    def put(y): im[y[1]][y[3]:y[3]+len(y[4])]=y[4]
    for x in L[i0:k]:
        if x[2]==b'W':
            if mode=='all': put(x)
            else: pend[x[1]].append(x)
        elif x[2]==b'F':
            for y in pend[x[1]]: put(y)
            pend[x[1]]=[]
    if mode=='some':
        for q in pend:
            for y in q:
                if r.random()<0.5: put(y)
    return im
so={'1.2':4096,'1.1':0,'1.0':(S//512-16)//8*8*512,'0.90':(S//512//128*128-128)*512}[ver]
b64=lambda b:base64.b64encode(b).decode()
def check(k,mode):
    tag='%d-%s'%(k,mode); im=members(k,mode); acked={}
    for x in L[i0:k]:
        if x[2]==b'M' and x[4][:2]==b'A ': _,b,v=x[4].split(); acked[int(b)]=int(v)
    y=L[k-1]; R=dict(cut=k-i0,mode=mode,prev=(y[1],y[2].decode(),y[3],y[4][:40].decode('latin1') if y[2]==b'M' else len(y[4])),sb=[b64(m[so:so+(4096 if ver=='0.90' else 512)]) for m in im])
    if C.get('bm'): R['bm']=[b64(m[so+C['bm']*512:so+C['bm']*512+512]) for m in im]
    devs=[]
    for i,m in enumerate(im):
        open(fn[i],'wb').write(m); devs.append(subprocess.run('losetup -f --show '+fn[i],shell=True,stdout=subprocess.PIPE,text=True).stdout.strip())
    kmsg(tag); R.update(assemble(devs,ver))
    if R['run'] and C.get('force'):
        stop(); wr('/sys/module/raid456/parameters/start_dirty_degraded','1',True); e=R['run']; R.update(assemble(devs,ver)); R['refused']=e; wr('/sys/module/raid456/parameters/start_dirty_degraded','0',True)
    if not R['run']:
        d=Dio('/dev/md0'); size=R['sectors']; BL=[b*8 for b in range(0,size//8,max(1,size//8//C.get('blocks',96)))]
        def readall():
            bad=[];o={}
            for b in BL:
                try: x=d.r(4096,b*512)
                except OSError as e: bad.append((b,repr(e))); continue
                vs=[]
                for s in range(8):
                    q=x[s*512:s*512+512]
                    if q!=q[:16]*32 or q[:7]!=b'B%06d'%b: bad.append((b,'garbage',q[:16].decode('latin1'))); break
                    vs.append(int(q[8:15]))
                else:
                    o[b]=tuple(vs)
                    if min(vs)<acked.get(b,0): bad.append((b,'acked %d got %d'%(acked.get(b,0),min(vs))))
            return bad,o
        b1,o1=readall(); wait(60); os.sync(); time.sleep(0.02); b2,o2=readall(); R['bad_first']=b1[:6]; R['bad_after']=b2[:6]; R['nbad']=(len(b1),len(b2)); R['changed']=sum(o1.get(b)!=o2.get(b) for b in BL)
        wr(MD+'sync_action','check',True); wait(60); R['mismatch_after']=rd(MD+'mismatch_cnt'); d.close()
        R['end']={x:rd(MD+x) for x in ('degraded','resync_start','array_state')}
    R['dmesg']=[x for x in dmesg(tag) if not re.search('active with|stopped|algorithm|personality',x)][:14]
    stop(); [subprocess.run('losetup -d '+x,shell=True) for x in devs]
    J.write(json.dumps(R)+'\n'); J.flush(); return R
st={}; t0=time.time()
for q,k in enumerate(pick):
    for mode in ('all','lost','some'):
        try: R=check(k,mode)
        except Exception as e: print('CHECK-ERROR',k,mode,repr(e)); stop(); sh('losetup -D',ok=False,quiet=True); continue
        nb=R.get('nbad',(0,0)); key=(R['run'],R['degraded'],nb[0]>0,nb[1]>0,R.get('refused'),(R.get('mismatch_after') or '0')!='0'); st[key]=st.get(key,0)+1
    if time.time()-t0>C.get('limit',600): print('time limit at',q); break
print('(run, degraded, bad at first, bad after resync, refused before, mismatch) count')
for k,v in sorted(st.items(),key=str): print('SUMMARY',C['name'],k,v)
json.dump([(s,d,t.decode(),o,(b[:40].decode('latin1') if t==b'M' else len(b))) for s,d,t,o,b in L[i0:]],open(OUT+'/order.json','w'))
