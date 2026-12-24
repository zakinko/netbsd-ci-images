# FreeBSD: fsck_ffs of src/ without the change (base), with it (fix), with the one of
# the free map too (fix2), with the one of the cache as well (fix3) and with all
# and the sanitizers (asan) into w/, and the warnings the change adds.  Arg: the diff.
D=$HOME/$1; S=$HOME/src; cp /sbin/fsck_ffs $HOME/w/f.inst; cd $S/sbin/fsck_ffs
warn() {
	cc -Wall -Wextra -Wshadow -Wconversion -Wsign-compare -Wformat=2 -I. -I../mount -I$S/sys/ufs/ffs -fsyntax-only inode.c pass1.c fsutil.c 2>&1 |
	    grep warning: | sed -E 's/:[0-9]+:[0-9]+:/:/' | sort > $HOME/warn.$1
}
build() {	# name make-args
	v=$1; shift; make -s SRCTOP=$S MK_MAN=no clean > /dev/null 2>&1
	make SRCTOP=$S MK_MAN=no "$@" > $HOME/mk.log 2>&1 || tail -30 $HOME/mk.log
	f=$(find . /usr/obj -name fsck_ffs -type f -perm -u+x 2>/dev/null | head -1); cp $f $HOME/w/f.$v; nm $f | grep -c __asan
}
build base; warn base
cd $S; patch -p1 -f -i $D < /dev/null; cd sbin/fsck_ffs
build fix; cd $S; patch -p1 -f -i ${D%.diff}-map.diff < /dev/null; cd sbin/fsck_ffs
build fix2; cd $S; patch -p1 -f -i ${D%.diff}-cache.diff < /dev/null; cd sbin/fsck_ffs
build fix3; warn fix; build asan DEBUG_FLAGS="-g -fsanitize=address,undefined"
echo "R warnings $(wc -l < $HOME/warn.base) and $(wc -l < $HOME/warn.fix), new:"; comm -13 $HOME/warn.base $HOME/warn.fix
cd $HOME/w; ls -l f.*; cmp -s f.base f.fix && echo "R SAME"; true
