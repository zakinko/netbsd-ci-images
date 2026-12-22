sudo apt-get -qy install kmod xz-utils >/dev/null; P=pool/main/l/linux
D() { bash lab/debkernel.sh "$1" work/x86 work/x$2 work/k$2; }
D https://archive.debian.org/debian/$P/linux-image-3.2.0-4-amd64_3.2.78-1_amd64.deb 32
D https://archive.debian.org/debian/$P/linux-image-3.16.0-6-amd64_3.16.56-1+deb8u1_amd64.deb 316
D https://deb.debian.org/debian/$P/linux-image-6.1.0-50-amd64-unsigned_6.1.176-1_amd64.deb 61
D https://deb.debian.org/debian/$P/linux-image-6.12.117+deb13-amd64-unsigned_6.12.117-1_amd64.deb 612
cp work/bzImage work/k74; cp -a work/x86 work/x74
r() { v=$1 m=$2; shift 2; echo $m > work/mode; echo k$v > work/who; TMO=900 bash lab/run.sh work/k$v work/x$v lab/g/old.py $m-$v 3000 work/mode work/who "$@"; }
for v in 32 316 74; do r $v make; done
F=$(ls out/make-32/k32-*r0*.gz out/make-316/k316-*r0*.gz out/make-74/k74-*.gz)
for v in 32 316 61 612 74; do r $v read $F; done
