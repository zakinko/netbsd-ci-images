exec(open('/lib.py').read()); s=open('/base.py').read().split("\nfor lay in")[0].split('\n',1)[1]; exec(s); print(os.uname().release)
pos4_=pos4
def pos4(limit=None): n=int(rd('/sys/block/md0/size')); return range(0,n//64*64-64,64)
for lay in ('n2','f2'): one(lay,512,'4M',sz=64*Mb,cnt=60); one(lay,64,'4M',sz=48*Mb,cnt=60); one(lay,512,'',sz=200*Mb,cnt=30)
