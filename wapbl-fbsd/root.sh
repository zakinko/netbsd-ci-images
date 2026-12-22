#!/bin/sh
# ubuntu で走る: in/ と daily の base と etc から root/ を作る。
mkdir root; B=https://nycdn.netbsd.org/pub/NetBSD-daily/HEAD/$(cat in/snap)/amd64/binary
for s in base etc; do curl --retry 8 --retry-all-errors --retry-delay 30 -sSfL $B/sets/$s.tar.xz | sudo tar -xJpf - -C root || exit 1; done
for v in ctl v1; do
	sudo mkdir -p root/$v
	for p in fsck_ffs tunefs dumpfs fsdb dump; do sudo cp in/$v/$p root/$v/; done
	sudo chmod 755 root/$v/*
done
sudo cp wapbl-fbsd/rc wapbl-fbsd/rc.suj root/etc/
