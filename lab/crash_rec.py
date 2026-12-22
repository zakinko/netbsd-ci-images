# phase 1: run a workload on virtio disks behind recsrv.py
exec(open('/lib.py').read())
C=json.load(open(__import__('glob').glob('/*.json')[0])); n=C['n']; disks=['/dev/vd'+chr(97+i) for i in range(C['disks'])]; mark=Dio('/dev/vd'+chr(97+C['disks']),512,os.O_WRONLY); ml=threading.Lock()
def M(t):
    with ml: mark.w(t.encode().ljust(512,b'\0'),0)
wr('/proc/sys/dev/raid/speed_limit_max',str(C.get('speed',200000))); wr('/proc/sys/dev/raid/speed_limit_min',str(min(1000,C.get('speed',1000))))
sp=disks[n:] if C.get('spare') else []
sh('yes | mdadm --create /dev/md0 --run --homehost=none --name=t --uuid=00112233:44556677:8899aabb:ccddeeff %s --raid-devices=%d %s %s'%(C['args'],n,'--write-journal=%s'%disks[n] if C.get('jr') else '--spare-devices=%d'%len(sp) if sp else '',' '.join(disks[:n]+sp)))
wr(MD+'safe_mode_delay','0.020')
if C.get('jmode'): wr(MD+'journal_mode',C['jmode'])
if os.path.exists(MD+'bitmap/time_base'): wr(MD+'bitmap/time_base','1')
size=int(rd('/sys/block/md0/size')); BL=[b*8 for b in range(0,size//8,max(1,size//8//C.get('blocks',96)))]
stamp=lambda b,v:(b'B%06dV%07d\n'%(b,v))*256
if not C.get('early'): wait()
d=Dio('/dev/md0')
for b in BL: d.w(stamp(b,0),b*512)
os.fsync(d.fd); d.close()
if not C.get('early'): time.sleep(2.5)
print('array sectors',size,'state',rd(MD+'sync_action'))
M('START'); stopf=threading.Event(); T=8; ver={}
def worker(k,seed):
    d=Dio('/dev/md0'); r=random.Random(seed)
    while not stopf.is_set():
        b=r.choice(BL[k::T]); v=ver[b]=ver.get(b,0)+1
        try: d.w(stamp(b,v),b*512)
        except OSError as e: M('X %d %d %r'%(b,v,e.errno)); time.sleep(0.05); continue
        M('A %d %d'%(b,v))
        if r.random()<0.10: time.sleep(r.random()*0.25)
    d.close()
nb=0
def burst(t):
    global nb; nb+=1; stopf.clear(); L=[threading.Thread(target=worker,args=(k,nb*100+k)) for k in range(T)]
    [x.start() for x in L]; time.sleep(t); stopf.set(); [x.join() for x in L]
for step in C['steps']:
    print(step)
    if step[0]=='burst':
        for _ in range(step[1]): burst(step[2]); M('PAUSE'); time.sleep(0.12)
    elif step[0]=='during':   # an event while writing
        t=threading.Thread(target=burst,args=(step[2],)); t.start(); time.sleep(step[2]/3); M('EVENT '+step[1])
        if step[1].startswith('mark:'): M(step[1][5:])
        else: sh(step[1],ok=False); M('EVENT done')
        t.join()
    elif step[0]=='sh': M('EVENT '+step[1]); sh(step[1],ok=False); M('EVENT done')
    elif step[0]=='mark': M(step[1])
    elif step[0]=='sleep': time.sleep(step[1])
    elif step[0]=='wait': wait()
sh('cat /proc/mdstat'); sh('mdadm --detail /dev/md0',ok=False); M('STOP'); sh('mdadm --stop /dev/md0',ok=False); M('END')
sh('dmesg | grep -E "md|raid" | tail -40',ok=False)
