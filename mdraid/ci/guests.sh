#!/bin/sh
# guests.sh MDTEST|MDKASAN plain|kasan|before|short [sector size]: the disks
# and NetBSD, and Linux if LINUX is set to an image of Debian, "trixie/13";
# all in vm/
set -eu
kernel=in/netbsd.$1 module=in/mdraid.$2 bs=${3:-512}
sets=https://cdn.netbsd.org/pub/NetBSD/NetBSD-11.1/amd64/binary/sets
O="-q -i vm/guestkey -o ConnectTimeout=5 -o IdentitiesOnly=yes
-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null"

get()
{
	curl --retry 8 --retry-all-errors --retry-delay 20 -fsSL "$@"
}

up()	# ssh arguments: wait for a guest
{
	n=0
	until ssh $O "$@" true; do
		n=$((n + 1))
		if [ $n -ge 60 ]; then
			for f in vm/*.log vm/*.out; do
				echo "== $f"
				tail -n 40 "$f"
			done
			exit 1
		fi
		sleep 3
	done
}

mkdir -p vm root
ssh-keygen -q -t ed25519 -N '' -C ci -f vm/guestkey

for s in base etc; do
	get $sets/$s.tar.xz | sudo tar -xJpf - -C root
done
r=root/root
sudo mkdir -p $r/.ssh $r/t/w root/kern root/proc
sudo cp vm/guestkey.pub $r/.ssh/authorized_keys
sudo cp mdraid/ci/rc root/etc/rc
echo 'PermitRootLogin yes' | sudo tee -a root/etc/ssh/sshd_config >/dev/null
sudo ssh-keygen -q -t ed25519 -N '' -C ci -f root/etc/ssh/ssh_host_ed25519_key
sudo cp in/dm.kmod in/mdassemble in/pattern in/rw in/hostile $r/
sudo cp $module $r/dm_target_mdraid.kmod
sudo chmod 755 $r $r/mdassemble $r/pattern $r/rw $r/hostile
sudo cp -p $r/mdassemble $r/pattern root/usr/bin/
(cd mdraid && tar -cf - netbsd/tests tests/vectors) | sudo tar -xf - -C $r/t
sudo chown -R 0:0 $r
sudo chmod 700 $r/.ssh
truncate -s 3g vm/n.raw
sudo mke2fs -q -t ext2 -O none,filetype,sparse_super -I 128 -b 4096 -d root \
    -F vm/n.raw
sudo chmod 666 vm/n.raw

python3 mdraid/tests/round/disks.py $PWD/vm/disks.sock $PWD/vm/disks.ctl 5 12 \
    >vm/disks.out 2>&1 &
sleep 2
disks='-device virtio-scsi-pci,id=s0'
for i in 0 1 2 3 4; do
	disks="$disks -blockdev driver=raw,node-name=n$i,file.driver=nbd"
	disks="$disks,file.server.type=unix,file.server.path=$PWD/vm/disks.sock"
	disks="$disks,file.export=$i -device scsi-hd,drive=n$i,bus=s0.0"
	disks="$disks,scsi-id=$i,serial=mdt$i,werror=report,rerror=report"
	disks="$disks,logical_block_size=$bs,physical_block_size=$bs"
done
q='qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 2 -display none
-monitor none -no-reboot -device virtio-rng-pci -device virtio-net-pci,netdev=n'

$q -m 2048 -kernel $kernel -append 'console=com root=ld0d rw' $disks \
    -drive if=virtio,format=raw,file=vm/n.raw -serial file:vm/n.log \
    -netdev user,id=n,hostfwd=tcp:127.0.0.1:22943-:22 >vm/n.out 2>&1 &

if [ -n "${LINUX:-}" ]; then
	get https://cloud.debian.org/images/cloud/${LINUX%/*}/latest/debian-${LINUX#*/}-genericcloud-amd64.qcow2 \
	    -o vm/l.qcow2
	gcc -O2 -static -pthread -o vm/rw mdraid/tests/round/rw.c
	printf 'instance-id: md\nlocal-hostname: lin\n' >vm/meta-data
	printf '#cloud-config\nssh_authorized_keys:\n  - %s\n' \
	    "$(cat vm/guestkey.pub)" >vm/user-data
	(cd vm && genisoimage -quiet -output l.iso -volid cidata -joliet -rock \
	    user-data meta-data)
	# The BIOS looks at one disk only, by itself at the first of the array.
	$q -m 1024 $disks -drive if=none,id=l,file=vm/l.qcow2 \
	    -device virtio-blk-pci,drive=l,bootindex=1 \
	    -drive if=virtio,format=raw,readonly=on,file=vm/l.iso \
	    -serial file:vm/l.log \
	    -netdev user,id=n,hostfwd=tcp:127.0.0.1:22941-:22 >vm/l.out 2>&1 &
	up -p 22941 debian@127.0.0.1
	scp $O -P 22941 vm/rw debian@127.0.0.1:rw
	ssh $O -p 22941 debian@127.0.0.1 sudo sh -s <mdraid/ci/linux.sh
fi

up -p 22943 root@127.0.0.1
ssh $O -p 22943 root@127.0.0.1 sh -s <<'X'
uname -v
/sbin/modstat | grep dm
for i in 0 1 2 3 4; do
	dd if=/dev/rsd${i}d of=/dev/null bs=4k count=1 2>&1 | tail -1
done
cksum /root/dm_target_mdraid.kmod
X
cksum $module
cat in/rev
