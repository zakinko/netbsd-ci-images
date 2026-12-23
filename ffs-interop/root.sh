#!/bin/sh
# ubuntu で走る: root.sh <版>: in/ と daily の base と etc から root/ を作る。
mkdir root; B=https://nycdn.netbsd.org/pub/NetBSD-daily/HEAD/$(cat in/snap)/amd64/binary
for s in base etc; do curl --retry 8 --retry-all-errors --retry-delay 30 -sSfL $B/sets/$s.tar.xz | sudo tar -xJpf - -C root || exit 1; done
for v in "$@"; do
	sudo mkdir -p root/$v; for p in in/$v/*; do [ ${p##*/} = netbsd ] || sudo cp -R $p root/$v/; done; sudo chmod -R a+rx root/$v
done
sudo cp root/etc/rc root/etc/rc.orig; sudo cp ffs-interop/rc root/etc/rc
