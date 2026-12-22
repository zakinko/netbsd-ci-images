#!/bin/bash
# The guest's root and the programs around it, none of them the module.
#   utils.sh OUT
set -e
. $(dirname $0)/pins.sh
out=$(realpath -m $1); mkdir -p $out/bin; w=$HOME/u; mkdir -p $w; cd $w
rustup toolchain install stable --profile minimal > /dev/null 2>&1; rustup default stable; rustc --version
for r in hammer2-utils:$UTILS_SHA hammer2-fuse:$FUSE_SHA; do
	n=${r%:*}
	git clone -q https://github.com/kusumi/$n; git -C $n checkout -q ${r#*:}
	(cd $n && cargo build --locked --release 2>&1 | tail -3)
done
cp hammer2-utils/target/release/{hammer2,newfs_hammer2,fsck_hammer2} hammer2-fuse/target/release/hammer2-fuse $out/bin/
for i in 1 2 3 4 5; do
	git clone -q --depth 1 --branch $XFSTESTS https://git.kernel.org/pub/scm/fs/xfs/xfstests-dev.git xfstests && break
	sleep $((i * 20))
done
(cd xfstests && make configure && ./configure && make -C lib && make -C ltp fsx fsstress) > xfst.log 2>&1 || { tail -30 xfst.log; exit 1; }
cp xfstests/ltp/{fsx,fsstress} $out/bin/
file -L $out/bin/fsx | grep -q ELF || cp xfstests/ltp/.libs/{fsx,fsstress} $out/bin/
cat > Dockerfile <<'D'
FROM ubuntu:24.04
RUN apt-get -q update && DEBIAN_FRONTEND=noninteractive apt-get -qy install --no-install-recommends \
    gcc make perl python3 kmod libelf-dev libssl3t64 libaio1t64 libacl1 libattr1 libuuid1 procps util-linux \
    fuse3 e2fsprogs attr acl bc strace iproute2 nfs-common nfs-kernel-server
D
docker build -q -t h2root .
c=$(docker create h2root); docker export $c | zstd -q -T0 -o $out/root.tar.zst
ls -l $out $out/bin
