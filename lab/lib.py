# common guest helpers: run mdadm, read and write sysfs, make loop members
import os,subprocess,struct,time,glob,json,shutil,re,mmap,threading,random,sys
OUT='/w/out'; SEC=512; MD='/sys/block/md0/md/'
def sh(c,ok=True,quiet=False):
    r=subprocess.run(c,shell=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True)
    if not quiet: print('$',c); print(r.stdout,end='')
    if r.returncode and not quiet: print('rc',r.returncode)
    if ok and r.returncode: raise SystemExit('FAILED '+c)
    return r.stdout
def rd(p):
    try: return open(p).read().strip()
    except OSError as e: return repr(e)
def wr(p,v,quiet=False):
    e=0
    try:
        with open(p,'w') as f: f.write(v)
    except OSError as x: e=x.errno
    if not quiet: print('echo',v,'>',p,e or '')
    return e
class Dio:
    def __init__(s,p,n=4096,flags=os.O_RDWR): s.fd=os.open(p,flags|os.O_DIRECT); s.m=mmap.mmap(-1,n)
    def w(s,b,o): s.m[:len(b)]=b; return os.pwritev(s.fd,[memoryview(s.m)[:len(b)]],o)
    def r(s,n,o): os.preadv(s.fd,[memoryview(s.m)[:n]],o); return bytes(s.m[:n])
    def close(s): os.close(s.fd)
def wait(t=600):
    for _ in range(int(t/0.05)):
        if not os.path.exists(MD+'sync_action') or rd(MD+'sync_action')=='idle': return
        time.sleep(0.05)
    print('sync TIMEOUT')
def md_node():
    if not os.path.exists('/sys/block/md0'): 
        if wr('/sys/module/md_mod/parameters/new_array','md0',True):
            if not os.path.exists('/dev/md0'): os.mknod('/dev/md0',0o60600,os.makedev(9,0))
            try: os.close(os.open('/dev/md0',os.O_RDONLY))
            except OSError: pass
def stop(): sh('mdadm --stop /dev/md0',ok=False,quiet=True)
def assemble(devs,ver,state='active'):
    """hand the members to the kernel directly, so that mdadm does not judge"""
    R={}; md_node(); wr(MD+'metadata_version',ver,True)
    R['new_dev']=[wr(MD+'new_dev',rd('/sys/block/%s/dev'%d[5:]),True) for d in devs]
    R['run']=wr(MD+'array_state',state,True)
    for k in ('array_state','degraded','resync_start','sync_action','sync_completed','bitmap_type','logical_block_size','consistency_policy'): R[k]=rd(MD+k) if os.path.exists(MD+k) else None
    R['dev']=[(rd(MD+'dev-%s/state'%d[5:]),rd(MD+'dev-%s/slot'%d[5:]),rd(MD+'dev-%s/recovery_start'%d[5:])) if os.path.exists(MD+'dev-%s/state'%d[5:]) else None for d in devs]
    R['sectors']=int(rd('/sys/block/md0/size')); return R
def kmsg(tag): open('/dev/kmsg','w').write('TRY %s\n'%tag)
def dmesg(tag):
    t=subprocess.run('dmesg',shell=True,stdout=subprocess.PIPE,text=True).stdout.split('TRY %s\n'%tag)[-1]
    return [l.split('] ',1)[-1] for l in t.split('\n') if 'md' in l and 'capacity' not in l]
def case(name,fn):
    print('=== case',name,flush=True)
    try: fn()
    except (SystemExit,Exception) as e:
        import traceback; print('CASE-ERROR',name,repr(e)); traceback.print_exc(file=sys.stdout)
    stop()
# ---- members as files on tmpfs, saved as <u64 offset, u64 length, data>* in gzip
import gzip
K4=4096
def ext(p):
    f=os.open(p,os.O_RDONLY); e=os.fstat(f).st_size; o=0; L=[]
    while o<e:
        try: a=os.lseek(f,o,os.SEEK_DATA)
        except OSError: break
        b=os.lseek(f,a,os.SEEK_HOLE); L.append((a,b-a)); o=b
    os.close(f); return e,L
def save(name,files):
    for i,p in enumerate(files):
        e,L=ext(p)
        with gzip.open('%s/%s.m%d.ext.gz'%(OUT,name,i),'wb',3) as g, open(p,'rb') as f:
            g.write(struct.pack('<QQ',e,1<<63))
            for a,n in L:
                while n:
                    f.seek(a); b=f.read(min(n,1<<20))
                    if any(b): g.write(struct.pack('<QQ',a,len(b))+b)
                    a+=len(b); n-=len(b)
def load(src,dst):
    with gzip.open(src,'rb') as g, open(dst,'wb') as f:
        f.truncate(struct.unpack('<QQ',g.read(16))[0])
        while 1:
            h=g.read(16)
            if len(h)<16: break
            a,n=struct.unpack('<QQ',h); f.seek(a); f.write(g.read(n))
_n=[0]
def files(sizes,tag=None):
    _n[0]+=1; L=['/w/%s-%d'%(tag or 'f%d'%_n[0],i) for i in range(len(sizes))]
    for p,s in zip(L,sizes):
        with open(p,'wb') as f: f.truncate(s)
    return L
def loops(fs,opt=''): return [sh('losetup -f --show %s %s'%(opt,p),quiet=True).strip().split('\n')[-1] for p in fs]
def unloop(ds): [sh('losetup -d '+d,ok=False,quiet=True) for d in ds]
def copy(fs,tag): return [shutil.copy(p,'/w/%s-%d'%(tag,i)) and '/w/%s-%d'%(tag,i) for i,p in enumerate(fs)]
def snap(fs,tag): os.sync(); return copy(fs,tag)
UU='00112233:44556677:8899aabb:ccddeeff'
def create(ds,args,extra='',ok=True):
    md_node(); return sh('yes | mdadm --create /dev/md0 --run --homehost=none --name=t --uuid=%s %s --raid-devices=%d %s %s'%(UU,args,len(ds),' '.join(ds),extra),ok=ok)
stampb=lambda s,v=0:(b'S%015dV%014d\n'%(s,v))*(K4//32)   # 32 bytes: array sector, version
def stamps(pos,v=0,dev='/dev/md0'):
    d=Dio(dev)
    for s in pos: d.w(stampb(s,v),s*512)
    os.fsync(d.fd); d.close()
def readst(pos,dev='/dev/md0'):
    """version found at each position, or a note"""
    d=Dio(dev); R={}
    for s in pos:
        try: b=d.r(K4,s*512)
        except OSError as e: R[s]='E%d'%e.errno; continue
        q=b[:32]; R[s]=int(q[17:31]) if b==q*(K4//32) and q[:17]==b'S%015dV'%s else 'other:'+q[:31].decode('latin1')
    d.close(); return R
def tally(R):
    c={}
    for v in R.values(): c[str(v)]=c.get(str(v),0)+1
    return c
def pos4(limit=None):
    n=int(rd('/sys/block/md0/size')); return range(0,n//8*8,8)
def sbo(p,ver):
    n=os.path.getsize(p)//512; return {'1.2':8,'1.1':0,'1.0':(n-16)//8*8,'0.90':n//128*128-128}[ver]*512
def addsum(s,d):
    """a changed word adds its difference to the stored sum"""
    s+=d
    while s>>32: s=(s&0xffffffff)+(s>>32)
    return s
def edit(p,ver,ch):
    """change fields of a 1.x superblock: [(offset, struct code, new value)]; the stored sum follows by the difference"""
    o=sbo(p,ver)
    with open(p,'r+b') as f:
        f.seek(o); b=bytearray(f.read(4096)); w=lambda:sum(struct.unpack('<54I',b[:216]))+sum(struct.unpack('<9I',b[220:256]))+sum(struct.unpack('<%dI'%((4096-256)//4),b[256:]))
        a=w()
        for q,c,v in ch: struct.pack_into('<'+c,b,q,v)
        d=w()-a; s=struct.unpack_from('<I',b,216)[0]
        struct.pack_into('<I',b,216,addsum(s,d) if d>=0 else (s+d if s+d>0 else (s+d)%0xffffffff)); f.seek(o); f.write(b)
def field(p,ver,q,c):
    with open(p,'rb') as f: f.seek(sbo(p,ver)+q); return struct.unpack('<'+c,f.read(struct.calcsize('<'+c)))[0]
class Trace:
    T='/sys/kernel/tracing/'
    def __enter__(s):
        wr(s.T+'trace','',True); wr(s.T+'events/block/block_rq_issue/enable','1',True); wr(s.T+'events/block/block_rq_complete/enable','1',True); wr(s.T+'tracing_on','1',True); return s
    def __exit__(s,*a):
        wr(s.T+'tracing_on','0',True); s.t=[re.sub(r'^.*?\] \S+\s+','',l) for l in open(s.T+'trace').read().split('\n') if ': block_rq' in l]; wr(s.T+'events/block/enable','0',True)
def tries(tag,fs,ver,st='active',opt='',keep=False):
    ds=loops(fs,opt); kmsg(tag); R=assemble(ds,ver,st); print('TRY',tag,json.dumps(R)); print('   '+'\n   '.join(dmesg(tag)[:12]),flush=True)
    if not keep: stop(); unloop(ds)
    return R,ds
