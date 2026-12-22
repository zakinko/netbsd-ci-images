P=pool/main/l/linux
r() { TMO=3000 bash lab/run.sh $2 $3 lab/g/$4.py $4-$1 5000 lab/g/stale.py; }
D() { bash lab/debkernel.sh "$1" work/x86 work/xs$2 work/ks$2; }
D https://deb.debian.org/debian/$P/linux-image-6.12.117+deb13-amd64-unsigned_6.12.117-1_amd64.deb 612
D https://deb.debian.org/debian/$P/linux-image-6.1.0-50-amd64-unsigned_6.1.176-1_amd64.deb 61
for v in 612 61; do r $v work/ks$v work/xs$v stale; r $v work/ks$v work/xs$v ask; done
