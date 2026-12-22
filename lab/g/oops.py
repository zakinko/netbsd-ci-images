exec(open('/lib.py').read()); w=open('/mode').read().strip(); a={'linear':'--level=linear','r0':'--level=0 --chunk=16'}[w.split('-')[0]]; v=w.split('-')[1]
fs=files([8<<20]*2,'z'); ds=loops(fs); create(ds,'--metadata=%s %s'%(v,a)); stop(); unloop(ds); print(rd('/sys/block/md0/md/array_state'))
for p in fs:
    if v=='0.90': continue
    edit(p,v,[(8,'I',field(p,v,8,'I')|1),(96,'i',8)])
sh('cp /w/z-* /w/out/'); print('ABOUT TO ASSEMBLE',w,flush=True); os.sync(); wr('/proc/sys/kernel/printk','8'); R,ds=tries(w,fs,v); print('SURVIVED',w)
