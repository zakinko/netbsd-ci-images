#!/bin/bash
# rootfs.sh <arch> <dir>: Alpine with mdadm and python, without running anything of that architecture
set -e; mkdir -p $2
docker run --rm -v $PWD/$2:/r alpine:3.25 sh -c "mkdir -p /r/etc/apk; cp -r /etc/apk/keys /r/etc/apk/; cp /usr/share/apk/keys/$1/* /r/etc/apk/keys/ 2>/dev/null; apk add -q --arch $1 --root /r --initdb --no-scripts --allow-untrusted -X https://dl-cdn.alpinelinux.org/alpine/v3.25/main alpine-base busybox mdadm python3 device-mapper losetup util-linux-misc $3; /bin/busybox chroot /r true 2>/dev/null; chmod -R u+rwX,go+rX /r; chown -R $(id -u):$(id -g) /r"
cd $2; for a in $(docker run --rm alpine:3.25 busybox --list-full | grep -E '^(bin|sbin|usr/bin|usr/sbin)/'); do [ -e $a ] || [ -L $a ] || { mkdir -p $(dirname $a); ln -s /bin/busybox $a; }; done
ls -l bin/busybox sbin/mdadm usr/bin/python3; du -sh .
