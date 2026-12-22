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
    if not os.path.exists('/sys/block/md0'): wr('/sys/module/md_mod/parameters/new_array','md0',True)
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
