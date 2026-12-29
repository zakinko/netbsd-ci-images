#!/bin/sh
# build.sh <variant>: the kernels, fsck_ffs and the rump libraries of trunk with the diffs of this variant, in out/, and
# the warnings that are new in the files that the diffs touch, in out/warnings
set -e
W=$PWD; v=$1; T=$HOME/tools; M=$T/bin/nbmake-amd64; D=$HOME/dest; O=$HOME/obj; mkdir -p out $D
set -- $(sed -n "s/^$v\(+*\): *\(.*\)/\1. \2/p" ffs-one/variants); [ $# -gt 0 ]; more=${1%.}; shift
X='-O2 -Wall -Wextra -Wshadow -Wcast-qual -Wconversion -Wsign-conversion -Wsign-compare -Wmissing-prototypes -Wstrict-prototypes -Wpointer-arith -Wformat=2 -Wundef'
norm() { grep -aE 'warning:' "$1" | sed -E 's/:[0-9]+:[0-9]+:/:/; s,^.*/src/,,' | sort | uniq -c | LC_ALL=C sort; }
kern() {	# config: build it
	(cd $HOME/src; ./build.sh -U -u $2 -V BUILDID= -m amd64 -j4 -O $O -T $T -D $D kernel=$1) > $HOME/k.log 2>&1 || { grep -aE ': (error|warning):' $HOME/k.log | head -40; tail -30 $HOME/k.log; exit 1; }
}
strict() {	# file: the objects of the changed files with more warnings, and with the analyzer
	C=$O/sys/arch/amd64/compile/PRTEST; : > $1
	for f in $files; do o=$(basename $f .c).o; case $f in
	sys/*.c) dir=$C; [ -f $C/$o ] || { echo "$o is not in this kernel"; continue; };;
	sbin/fsck_ffs/*.c) dir=$HOME/src/sbin/fsck_ffs; [ -f $HOME/src/$f ] || continue;;
	*) continue;;
	esac
	for c in "$X" -fanalyzer; do sleep 1; touch $HOME/src/$f; (cd $dir; $M NOGCCERROR=yes COPTS="$c" $o) >> $1 2>&1 || { tail -5 $1; exit 1; }; done; done
}
WE=; case $v in *nw|nowapbl) WE='-V NOGCCERROR=yes';; esac	# trunk without WAPBL does not build with -Werror either
base() { (cd $HOME/src; git checkout -q -f .; cp $W/ffs-one/PRTEST sys/arch/amd64/conf/
	(cat $W/ffs-one/PRTEST; echo 'no options DIAGNOSTIC') > sys/arch/amd64/conf/PRTESTG
	(cat $W/ffs-one/PRTEST; printf 'options DIAGNOSTIC\noptions LOCKDEBUG\nmakeoptions KASAN=1\noptions KASAN\noptions KASAN_PANIC\nno options SVS\n') > sys/arch/amd64/conf/PRTESTK); }
# inj-*: failures put in for a test, not to be sent
case "$*" in *inj-*) files=;; *) files=$(for d; do sed -n 's,^+++ [b/]*,,p' ffs-one/diffs/$d.diff; done | sed 's/[[:space:]].*//' | sort -u);; esac
base; [ -z "$files" ] || { kern PRTEST "$WE"; strict $HOME/w.old; norm $HOME/w.old > $HOME/w.old.n; sleep 1; }
cd $HOME/src; for d; do patch -p$(grep -q '^+++ b/' $W/ffs-one/diffs/$d.diff && echo 1 || echo 0) < $W/ffs-one/diffs/$d.diff; done; git diff --stat; git diff > $W/out/diff
for d in ufs ffs lfs; do cp -f sys/ufs/$d/*.h $D/usr/include/ufs/$d/; done
cp -f sys/sys/wapbl*.h $D/usr/include/sys/; cd $W
if [ -n "$files" ]; then
	kern PRTEST "$WE"; cp $O/sys/arch/amd64/compile/PRTEST/netbsd out/netbsd.n; strict $HOME/w.new; norm $HOME/w.new > $HOME/w.new.n
	{ $T/bin/x86_64--netbsd-gcc --version | head -1; echo "diffs: $*"; echo "files:" $files; echo "the kernel builds with -Werror"; echo "flags: $X"; echo "and: -fanalyzer"
	echo "warnings in these files before: $(awk '{n += $1} END {print n + 0}' $HOME/w.old.n), after: $(awk '{n += $1} END {print n + 0}' $HOME/w.new.n)"; echo "difference:"; LC_ALL=C diff $HOME/w.old.n $HOME/w.new.n || :; } | tee out/warnings
else
	kern PRTEST "$WE"; cp $O/sys/arch/amd64/compile/PRTEST/netbsd out/netbsd.n
fi
kern PRTESTK '-V NOGCCERROR=yes'; cp $O/sys/arch/amd64/compile/PRTESTK/netbsd out/netbsd.k
[ -z "$more" ] || { kern PRTESTG '-V NOGCCERROR=yes'; cp $O/sys/arch/amd64/compile/PRTESTG/netbsd out/netbsd.g; }
cd $HOME/src
touch $HOME/stamp; sleep 1; touch sbin/fsck_ffs/*.c
for d in sbin/fsck_ffs sys/rump/librump/rumpvfs sys/rump/fs/lib/libffs sys/rump/fs/lib/liblfs sys/rump/fs/lib/libext2fs; do (cd $d; $M -j4 MKMAN=no dependall) > $HOME/l 2>&1 || { grep -a error: $HOME/l; tail -30 $HOME/l; exit 1; }; done
cp $(find sbin/fsck_ffs $O -path '*sbin/fsck_ffs/*' -name fsck_ffs -type f -perm -u+x -newer $HOME/stamp | head -1) $W/out/
for l in ffs lfs ext2fs; do cp $(find sys/rump/fs/lib/lib$l $O -name "librumpfs_$l.so.*[0-9]" -type f -newer $HOME/stamp | head -1) $W/out/librumpfs_$l.so; done
cp $(find sys/rump/librump/rumpvfs $O -name "librumpvfs.so.*[0-9]" -type f -newer $HOME/stamp | head -1) $W/out/librumpvfs.so
mkdir $W/out/bin; for p in $W/ffs-one/t/*.c; do $T/bin/x86_64--netbsd-gcc --sysroot=$D -O -Wall -static -o $W/out/bin/$(basename $p .c) $p -lpthread; done
cd $W/out; sha256sum netbsd.? fsck_ffs librump*
