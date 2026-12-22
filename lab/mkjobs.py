#!/usr/bin/env python3
# writes lab/jobs/<job>.sh for the runs that are cut in the middle
import json
J={}
def c(job,name,args,n,steps,extra=0,ver='1.2',bm=None,**k):
    sz=k.pop('size',8<<20); meta=[1<<20,1<<60] if ver=='1.2' else [0,(sz//512//128*128-128)*512]
    d=dict(name=name,args='--metadata=%s %s'%(ver,args),n=n,disks=n+extra,ver=ver,size=sz,steps=steps,meta=meta,**k)
    if bm: d['bm']=bm
    J.setdefault(job,[]).append((name,d))
BI='--bitmap=internal --bitmap-chunk=64K'; BN='--bitmap=none'
plain=[['burst',10,0.35]]
fail=[['burst',2,0.3],['during','mark:FAIL 1',1.2],['burst',2,0.3]]
swf=[['burst',2,0.3],['during','mdadm /dev/md0 --fail /dev/vdb',1.2],['burst',2,0.3]]
lv={'r1':('--level=1',3),'r5':('--level=5 --chunk=16',4),'r6':('--level=6 --chunk=16',5),'r10':('--level=10 --layout=n2 --chunk=16',4)}
for l,(a,n) in lv.items():
    c('crash-'+l,l+'-plain-nobm',a+' '+BN,n,plain); c('crash-'+l,l+'-plain-bm',a+' '+BI,n,plain,bm=8)
    c('fail-'+l,l+'-fail-nobm',a+' '+BN,n,fail,force=1); c('fail-'+l,l+'-fail-bm',a+' '+BI,n,fail,bm=8,force=1)
    f='' if l in('r1','r10') else ' --force'
    rs=[['burst',8,0.3],['wait'],['sleep',0.5]]
    c('sync-'+l,l+'-resync-nobm',a+f+' '+BN,n,rs,early=1,speed=1500); c('sync-'+l,l+'-resync-bm',a+f+' '+BI,n,rs,early=1,speed=1500,bm=8)
    reb=[['burst',1,0.3],['sh','mdadm /dev/md0 --fail /dev/vdb'],['burst',8,0.3],['wait'],['sleep',0.5],['burst',1,0.3]]
    c('rebuild-'+l,l+'-rebuild-nobm',a+' --assume-clean '+BN,n,reb,extra=1,spare=1,speed=1500,force=1)
    c('rebuild-'+l,l+'-rebuild-bm',a+' --assume-clean '+BI,n,reb,extra=1,spare=1,speed=1500,bm=8,force=1)
    rea=[['burst',1,0.3],['during','mdadm /dev/md0 --fail /dev/vdb',0.9],['sh','mdadm /dev/md0 --remove /dev/vdb'],['burst',2,0.3],['during','mdadm /dev/md0 --re-add /dev/vdb',1.5],['wait'],['burst',2,0.3]]
    c('rebuild-'+l,l+'-readd-bm',a+' '+BI,n,rea,bm=8,speed=1500,force=1)
c('fail-r1','r1-v90-fail','--level=1 '+BN,2,fail,ver='0.90'); c('fail-r1','r1-2-swfail','--level=1 '+BN,2,swf); c('crash-r1','r1-v90-plain','--level=1 '+BN,2,plain,ver='0.90')
c('crash-r1','r1-v90-plain-bm','--level=1 '+BI,2,plain,ver='0.90',bm=8)
jb=[['burst',12,0.35]]; dg=[['burst',2,0.3],['sh','mdadm /dev/md0 --fail /dev/vdb'],['burst',6,0.3]]
for l,(a,n) in lv.items():
    if l in('r5','r6'):
        for m in('through','back'): c('crash-jr',l+'-journal-'+m,a,n,jb,extra=1,jr=1,jmode='write-'+m); 
        c('crash-jr',l+'-journal-back-fail',a,n,dg,extra=1,jr=1,jmode='write-back',force=1)
c('crash-ppl','r5-ppl',lv['r5'][0]+' --consistency-policy=ppl',4,jb); c('crash-ppl','r5-ppl-16k','--level=5 --chunk=4 --consistency-policy=ppl',3,jb,size=16<<20); c('crash-ppl','r5-ppl-fail',lv['r5'][0]+' --consistency-policy=ppl',4,dg,force=1)
for l in('r1','r10','r5'): c('crash-llbm',l+'-llbm-plain',lv[l][0]+' --bitmap=lockless',lv[l][1],plain,bm=8); c('crash-llbm',l+'-llbm-fail',lv[l][0]+' --bitmap=lockless',lv[l][1],fail,bm=8,force=1)
idle=[['burst',1,0.2],['wait'],['sleep',0.8]]
for l,a,n in(('r1','--level=1',2),('f2','--level=10 --layout=f2 --chunk=16',4),('n2','--level=10 --layout=n2 --chunk=16',4),('r5','--level=5 --chunk=16 --force',3)): c('sync-idle','idle-'+l,a+' '+BN,n,idle,early=1,speed=4000,cuts=60)
for job,L in J.items():
    with open('lab/jobs/%s.sh'%job,'w') as f:
        for n,d in L: f.write("bash lab/crash.sh %s '%s' || true\n"%(n,json.dumps(d)))
