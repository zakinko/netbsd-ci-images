#!/bin/bash
# Put the guest's disk together: mkroot.sh ENVDIR (ktree.tar.zst root.tar.zst bin)
set -e
e=$(realpath $1); h=$(realpath $(dirname $0)); t=$(sudo mktemp -d $HOME/rootXXXX)
sudo tar -C $t --zstd -xf $e/root.tar.zst
sudo tar -C $t --zstd -xf $e/ktree.tar.zst
chmod +x $e/bin/*; sudo cp $e/bin/* $t/usr/local/bin/
sudo install -m 755 $h/init.sh $t/h2init
sudo mkdir -p $t/h2 $t/host $t/t $t/mnt/h2 $t/ref
sudo cp $h/*.py $h/*.sh $t/h2/
truncate -s 12G $e/root.ext4
sudo mkfs.ext4 -F -q -d $t $e/root.ext4
