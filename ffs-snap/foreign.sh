#!/bin/sh
# ubuntu で走る: foreign.sh <版>: log より後に書かれた fs を mount -f した時と、
# ro から rw への更新が失敗した時。版の kernel と、WAPBL の無い版-nw を使う。
V=$1; sh ffs-interop/root.sh $V; sudo cp ffs-snap/rc-cmd root/etc/rc; echo $V | sudo tee root/testver > /dev/null; cc -o sbr ffs-interop/sbraw.c
truncate -s 1500m root.raw; sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root -F root.raw; sudo chmod 666 root.raw; sudo rm -rf root
boot() {	# kernel、disk の引数、命令
	echo "$3" > cmd; truncate -s 64k cmd; rm -f l
	qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 2 -m 1024 -kernel in/$1/netbsd -append "console=com root=ld0d rw" \
	    -drive if=none,id=k0,format=raw,file=root.raw,snapshot=on -device virtio-blk-pci,drive=k0 \
	    -drive if=none,id=k1,format=raw,file=cmd -device virtio-blk-pci,drive=k1 $2 -device virtio-blk-pci,drive=k2 \
	    -display none -serial file:l -monitor none -no-reboot & q=$!; n=0
	while kill -0 $q 2> /dev/null && [ $n -lt 300 ]; do grep -aq KILLME l 2> /dev/null && { sleep 1; break; }; sleep 1; n=$((n + 1)); done
	kill -9 $q 2> /dev/null; wait $q 2> /dev/null; echo "$V [$1] $(echo "$3" | tr '\n' ';' | cut -c1-150)"; tr -d '\r' < l | grep -aE '^T[ #]|panic|KASSERT|fault' | grep -v KILLME | sed "s/^/$V   /"
}
sb() { echo "$V   sb $1: $(./sbr d.img)"; }
D="-drive if=none,id=k2,format=raw,file=d.img"
new() { rm -f d.img; truncate -s 160m d.img; boot $V "$D" "newfs -I -O$1 /dev/rld2d > /dev/null; mt -o log; put a 300; sync; put b 300; sync; put c 200; echo KILLME; sleep 100"; sb crashed; }
back() { cp d.img e.img; boot $V "$D" 'mt && { chk a 300; chk n 300; um; fs -n -f; }'; sb after; cp e.img d.img; boot $V "$D" 'fs -p; fs -n -f; mt && { chk a 300; chk n 300; um; }'; }
echo "#### $V: mount -f by a kernel without WAPBL, then back"
for o in 1 2; do for how in umount crash; do
	new $o; [ $how = umount ] && e=um || e='echo KILLME; sleep 100'
	boot $V-nw "$D" "mt; mt -f && { rm -rf /mnt/b; put n 300; sync; sync; $e; }"; sb "nw $how"; back
done; done
echo "#### $V: mount -f -o log of a filesystem that another system wrote, state after each write"
for w in ti ot cl; do
	new 2; python3 ffs-interop/poke.py d.img $w; sb poked; cp d.img before.img; : > d.log
	boot $V "-blockdev driver=file,node-name=f0,filename=d.img -blockdev driver=raw,node-name=r0,file=f0 -blockdev driver=file,node-name=l0,filename=d.log -blockdev driver=blklogwrites,node-name=k2,file=r0,log=l0,log-sector-size=512" 'mt; mt -f -o log && { put n 5; um; }'
	python3 ffs-snap/window.py before.img d.log $V | sed "s/^/$V   $w /"
done
echo "#### $V: the write back of the log fails once on the update to read/write"
new 2; cp d.img before.img
boot $V "-blockdev driver=file,node-name=f0,filename=d.img -blockdev driver=raw,node-name=r0,file=f0 -blockdev {\"driver\":\"blkdebug\",\"node-name\":\"k2\",\"image\":\"r0\",\"inject-error\":[{\"event\":\"pwritev\",\"iotype\":\"write\",\"errno\":5,\"once\":true}]}" 'mt -r; mt -u -o rw; mount | tail -1; sleep 45; echo x > /mnt/x; ls /mnt | wc -l; um'
sb "after the failed update"; back
echo "#### $V: no space for the log on the update to read/write"
rm -f d.img; truncate -s 160m d.img
boot $V "$D" 'newfs -I -O2 -s 8m /dev/rld2d > /dev/null; mt; dd if=/dev/zero of=/mnt/f bs=64k 2> /dev/null; df -k /mnt | tail -1; um'; sb full; cksum d.img
boot $V "$D" 'mt -r; mt -u -o rw,log; mount | tail -1; echo x > /mnt/x; sleep 45; echo KILLME; sleep 100'; sb "after the failed update"; cksum d.img
