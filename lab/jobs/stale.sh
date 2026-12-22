mkdir -p work/st; P=pool/main/l/linux
r() { TMO=3300 bash lab/run.sh $2 $3 lab/g/$4.py $4-$1 5000 lab/g/stale.py; }
r 74 work/bzImage work/x86 stale
r 74 work/bzImage work/x86 ask
