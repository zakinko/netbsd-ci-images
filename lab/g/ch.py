# two valid superblocks of different versions on one member: which one does mdadm take
exec(open('/lib.py').read()); M8=8<<20; VS=('1.0','1.1','1.2','0.90'); T={}
def mk(v,t):
    fs=files([M8],'h%s%d'%(v.replace('.',''),t)); ds=loops(fs); sh('yes | mdadm --create /dev/md0 --run --homehost=none --name=t%d --metadata=%s --level=1 --size=3M --bitmap=none --force --raid-devices=1 %s'%(t,v,ds[0]),quiet=True); stop(); unloop(ds); return fs[0]
def f():
    for t in (0,1):
        for v in VS: T[v,t]=mk(v,t)
        time.sleep(1.5)
    for a in VS:
        for b in VS:
            if a==b: continue
            p='/w/x'; shutil.copy(T[a,0],p); q=T[b,1]; o=sbo(q,b)
            with open(q,'rb') as g: g.seek(o); x=g.read(1024 if b=='1.1' else 4096)
            with open(p,'r+b') as g: g.seek(o); g.write(x)
            d=loops([p]); u=subprocess.run('mdadm -E '+d[0],shell=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True).stdout; print('CHOICE older',a,'newer',b,'->',re.findall(r'Version : (\S+)',u),re.findall(r'Creation Time : (.*)',u),[z for z in VS if open(p,'rb').read()[sbo(p,z):][:4]==b'\xfc\x4e\x2b\xa9']); unloop(d)
case('choice',f)
