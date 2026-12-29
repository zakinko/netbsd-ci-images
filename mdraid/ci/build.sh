#!/bin/sh
# build.sh: two kernels, dm and the target with and without KASAN, and the
# programs, in out/
set -eu
W=$PWD T=$HOME/tools D=$HOME/dest O=$HOME/obj S=$HOME/src
M=$T/bin/nbmake-amd64
mkdir -p out "$D"
K='-DKASAN -fsanitize=kernel-address --param asan-globals=0
--param asan-stack=1 --param asan-instrument-allocas=1
-fsanitize-address-use-after-scope -fasan-shadow-offset=0xDFFF900000000000'
K=$(echo $K)

die()	# log
{
	grep -a 'error' "$1" | head -20
	tail -30 "$1"
	exit 1
}

kernel()	# config, further words for build.sh
{
	c=$1; shift
	(cd "$S" && ./build.sh -U -u "$@" -V BUILDID= -m amd64 -j4 -O "$O" \
	    -T "$T" -D "$D" kernel=$c) >"$HOME/k.log" 2>&1 || die "$HOME/k.log"
	cp "$O/sys/arch/amd64/compile/$c/netbsd" out/netbsd.$c
}

target()	# source directory, name, further flags
{
	(cd "$1/netbsd/mdraid" && rm -f *.o *.kmod &&
	    CPPFLAGS="-DDIAGNOSTIC -DLOCKDEBUG ${3:-}" $M MKCTF=no \
	    NETBSDSRCDIR="$S" S="$S/sys" dm_target_mdraid.kmod) \
	    >"$HOME/m.log" 2>&1 || die "$HOME/m.log"
	cp "$1/netbsd/mdraid/dm_target_mdraid.kmod" out/mdraid.$2
	grep -aE '^[^ ]*gcc ' "$HOME/m.log" | head -1 >"$HOME/cc.$2"
}

A=$S/sys/arch/amd64/conf
cat >"$A/MDTEST" <<X
include "arch/amd64/conf/GENERIC"
options DIAGNOSTIC
options DEBUG
options LOCKDEBUG
makeoptions COPY_SYMTAB=1	# qemu -kernel leaves the symbols out
X
{
	cat "$A/MDTEST"
	echo 'makeoptions KASAN=1'
	echo 'options KASAN'
	echo 'options KASAN_PANIC'
	echo 'no options SVS'
} >"$A/MDKASAN"
kernel MDTEST
kernel MDKASAN -V NOGCCERROR=yes

(cd "$S/sys/modules/dm" && CPPFLAGS="-DDIAGNOSTIC -DLOCKDEBUG" \
    $M MKCTF=no NETBSDSRCDIR="$S" S="$S/sys" dependall) >"$HOME/m.log" 2>&1 ||
    die "$HOME/m.log"
cp "$(find "$O/sys/modules/dm" "$S/sys/modules/dm" -name dm.kmod 2>/dev/null |
    head -1)" out/dm.kmod

target "$W/mdraid" plain
target "$W/mdraid" kasan "$K"

# Controls: the code before its last change, and an array that is too short.
cp -R mdraid "$HOME/before"
(cd "$HOME/before" && patch -f -s -p1 <ci/before.diff)
target "$HOME/before" before
cp -R mdraid "$HOME/short"
io=netbsd/mdraid/mdraid_io.c
sed -i 's/kmem_zalloc(MDRAID_NREQS \*/kmem_zalloc((MDRAID_NREQS - 1) */' \
    "$HOME/short/$io"
if cmp -s mdraid/$io "$HOME/short/$io"; then
	echo "nothing made shorter"
	exit 1
fi
target "$HOME/short" short "$K"

# What the compiler can find in the target and the core, with the command that
# built the module.  A file that does not compile is no result.
X='-Wconversion -Wsign-conversion -Wsign-compare -Wshadow -Wcast-qual
-Wformat=2 -Wnull-dereference -Wduplicated-cond -Wlogical-op'
cc=$(sed 's, [^ ]*\.c -o .*,,; s, -c, ,g' "$HOME/cc.plain")
: >"$HOME/warnings"
for f in mdraid/netbsd/mdraid/*.c mdraid/src/*.c; do
	for a in "$X" -fanalyzer; do
		(cd mdraid/netbsd/mdraid &&
		    $cc $a -Wno-error -c "$W/$f" -o /dev/null) \
		    >"$HOME/w" 2>&1 || die "$HOME/w"
		grep -aE '/(mdraid|src)/[a-z0-9_]*\.[ch]:.*warning:' "$HOME/w" |
		    grep -a "$W/mdraid" | sed "s,$W/,," >>"$HOME/warnings" || :
	done
done
sort -u "$HOME/warnings" >out/warnings
echo "== $(wc -l <out/warnings) warnings in the target and the core"
head -40 out/warnings

C="$T/bin/x86_64--netbsd-gcc --sysroot=$D -O2 -g -std=gnu99 -Wall -Wextra
-D_NETBSD_SOURCE"
$C -Imdraid/src -Imdraid/tools -o out/mdassemble \
    mdraid/netbsd/mdassemble/mdassemble.c mdraid/tools/member.c \
    mdraid/src/*.c -lutil
$C -o out/rw mdraid/tests/round/rw.c -lpthread
$C -o out/pattern mdraid/tests/pattern.c
(cd mdraid && $C -o ../out/hostile tests/hostile.c tests/t_lib.c src/*.c)
cp "$HOME/rev" out/rev
ls -l out
sha256sum out/*
