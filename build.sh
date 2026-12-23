#!/bin/sh
# Build the kernel, the modules of geom, and what is needed to build more.
set -ex
top=$(pwd)
mkdir -p out/kernel w
uname -a
if [ ! -d /usr/src/sys/kern ]; then
	fetch -qo w/src.txz https://download.freebsd.org/releases/amd64/15.0-RELEASE/src.txz
	tar -xJf w/src.txz -C / usr/src/sys
fi
# config(8) points include paths there.
[ -e /sys ] || ln -s usr/src/sys /sys
ls -ld /sys
cd /usr/src/sys/amd64/conf
cat > DEBUG15 <<'C'
include GENERIC
ident DEBUG15
nooptions GEOM_RAID
options INVARIANTS
options INVARIANT_SUPPORT
options WITNESS
options WITNESS_SKIPSPIN
options KDB_UNATTENDED
nomakeoptions DEBUG
nomakeoptions WITH_CTF
makeoptions NO_MODULES=yes
C
config DEBUG15
cd ../compile/DEBUG15
make -s depend
make -s -j "$(sysctl -n hw.ncpu)"
cp kernel "$top/out/kernel/"
K=$(pwd)
for m in geom_raid geom_nop geom_gate; do
	(cd /usr/src/sys/modules/geom/$m
	make -s KERNBUILDDIR=$K SYSDIR=/usr/src/sys
	find -L . /usr/obj -name "$m.ko" -exec cp {} "$top/out/kernel/" \;)
done
rm -f ./*.o
cd /usr/src
find sys -name '*.h' ! -path 'sys/contrib/*' ! -path 'sys/gnu/*' > "$top/w/list"
find sys/conf sys/tools sys/geom sys/modules/geom sys/kern/*.m sys/amd64/compile/DEBUG15 sys/contrib/ck/include -type f >> "$top/w/list" || true
sort -u "$top/w/list" > "$top/w/list2"
tar -cJf "$top/out/sys.txz" -T "$top/w/list2"
ls -la "$top/out" "$top/out/kernel"
