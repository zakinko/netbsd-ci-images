#!/bin/sh
# build.sh <arch> <variant>...: kernels.  b base, 1 2 3 4 the diffs, d a delay before the lock, i a failure in ld_virtio_info, L LOCKDEBUG, n the wait in ld_virtio_flush() that others make room for
A=$1; shift; W=$PWD; H=$W/ld-virtio; O=$W/out; T=$HOME/tools; cd $HOME/src || exit 1
C=sys/arch/$A/conf; g=GENERIC
printf 'include "arch/%s/conf/%s"\nmakeoptions COPY_SYMTAB=1\n' $A $g > $C/LDV
printf 'include "arch/%s/conf/%s"\nmakeoptions COPY_SYMTAB=1\noptions DEBUG\noptions LOCKDEBUG\n' $A $g > $C/LDL
case $A in virt68k) for k in LDV LDL; do printf 'no config netbsd\nconfig netbsd root on ld0c type ffs\n' >> $C/$k; done ;; esac
X="-Wall -Wextra -Wshadow -Wcast-qual -Wconversion -Wsign-compare -Wmissing-prototypes -Wstrict-prototypes -Wpointer-arith -Wformat=2 -Wundef -fanalyzer"
P=sys/dev/pci; git log -1 --format='TREE %H %cd'
for v; do
	git checkout -q -- sys/dev; k=LDV
	for n in 1 2 3 4; do case $v in *$n*) git apply $H/f$n.diff || exit 1 ;; esac; done
	case $v in *n*) git apply $H/f5.diff || exit 1 ;; esac
	case $v in *d*) sed -i 's|^	usedidx = vq->vq_used_idx++;|	delay(20);	/* only to show the window */\n&|' $P/virtio.c
		case $v in *1*) ;; *) perl -0pi -e 's/(\tmutex_enter\(&vq->vq_uring_lock\);\n)(\tdelay\(20\);[^\n]*\n)/$2$1/' $P/virtio.c ;; esac ;; esac
	case $v in *i*) perl -0pi -e 's/(ld_virtio_info\(struct ld_softc \*ld, bool poll\)\n\{\n)/$1\tstatic int inject;\n/; s/(\tr = virtio_enqueue_prep\(vsc, vq, &slot\);\n)/$1\tif (r == 0 && inject++ == 2) {\n\t\tvirtio_enqueue_abort(vsc, vq, slot);\n\t\tr = EAGAIN;\n\t}\n/' $P/ld_virtio.c ;; esac
	case $v in *L*) k=LDL ;; esac
	echo "=== $v"; git diff --stat | tail -1; case $v in *[di]*) git diff -U2 | grep -A12 -B6 'delay(20)\|inject++' | head -40 ;; esac
	./build.sh -U -u -V BUILDID=$v -m $A -j5 -O $HOME/obj -T $T -D $HOME/dest kernel=$k > $HOME/k.log 2>&1 || { grep -a error $HOME/k.log | head; tail -20 $HOME/k.log; exit 1; }
	D=$HOME/obj/sys/arch/$A/compile/$k; mkdir -p $O/$v; cp $D/netbsd $O/$v/; truncate -s %1M $O/$v/netbsd; echo "KERNEL $v: $(strings $D/netbsd | grep -m1 '^NetBSD .*(LD')"
	case $v in b|1234|1234n) (cd $D && rm -f virtio.o ld_virtio.o && $T/bin/nbmake-$A NOGCCERROR=yes COPTS="-O2 $X" virtio.o ld_virtio.o; rm -f virtio.o ld_virtio.o) > $HOME/x.log 2>&1
		grep -E 'warning:' $HOME/x.log | grep -E 'virtio\.c' | sed -E 's/:[0-9]+:[0-9]+:/:/' | LC_ALL=C sort > $HOME/xw.$v; echo "EXTRA $v: $(wc -l < $HOME/xw.$v) warnings, $(ls $D/virtio.o 2>/dev/null)" ;; esac
done
[ ! -f $HOME/xw.1234n ] || { echo "NEW warnings:"; LC_ALL=C comm -13 $HOME/xw.b $HOME/xw.1234n; echo "END NEW"; }
