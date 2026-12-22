# Every vd[b-z] is a volume as a power cut left it; /host/list names them.
. /h2/lib.sh
load $H2KO
i=0
for n in $(cat /host/list); do
	d=/dev/vd$(printf "\\$(printf %o $((98 + i)))"); i=$((i + 1))
	note "$n on $d"
	mnt $d@TEST || { bad "$n does not mount"; continue; }
	python3 $H/crashck.py $M/crash /host/$n.acks || bad "$n"
	man $M/keep /t/k; cmp_ /host/keep.ref /t/k ''
	mkdir $M/after && python3 -c "
import random
for i in range(300): open('$M/after/a%d' % i, 'wb').write(random.Random(i).randbytes(3000 + i * 977))"
	umnt || continue
	mnt $d@TEST $M ro || { bad "$n does not mount again"; continue; }
	python3 $H/crashck.py $M/crash /host/$n.acks || bad "$n after writing"
	man $M/keep /t/k; cmp_ /host/keep.ref /t/k ''
	man $M /host/lx.$n; umnt
done
rmmod hammer2 || bad rmmod
exit $rcall
