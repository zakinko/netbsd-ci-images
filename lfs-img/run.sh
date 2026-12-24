#!/bin/sh
# run.sh NAME MB KIND NEWFSARGS...   amd64。root.raw と k/netbsd が隣に在ること。
N=$1; MB=$2; K=$3; shift 3
boot() { # mode image_opts
	truncate -s 0 x.raw; truncate -s 40M x.raw
	echo "$1 $K $ARGS" | dd of=x.raw conv=notrunc 2>/dev/null
	: > c.log
	timeout ${TMO:-900} qemu-system-x86_64 -M q35 -enable-kvm -cpu host -smp 2 -m 1536 -kernel k/netbsd \
	    -append "console=com root=ld0d rw" -drive if=virtio,format=raw,file=root.raw,snapshot=on \
	    -drive if=virtio,format=raw,file=${PFX:-}res/$N.img,$2 -drive if=virtio,format=raw,file=x.raw \
	    -display none -serial file:c.log -monitor none -no-reboot &
	P=$!
	while kill -0 $P 2>/dev/null; do
		if grep -q CRASHNOW c.log; then sleep 2; pkill -9 -f 'qemu-system-x86_64 -M q35'; break; fi
		if grep -qE 'db\{|panic:|db_more' c.log; then sleep 5; pkill -9 -f 'qemu-system-x86_64 -M q35'; echo "T PANIC"; break; fi
		sleep 1
	done
	wait $P 2>/dev/null
	tr -d '\r' < c.log | sed -n '/^T#/,$p' | grep -v '^\[.*WARNING' | tail -${TAIL:-90} | sed "s/^/$N $1| /"
	mkdir -p res/$N.$1; dd if=x.raw bs=1M skip=1 2>/dev/null | tar -xf - -C res/$N.$1 2>/dev/null
}
ARGS="$*"
if [ "$K" = refonly ]; then K=plain; boot ref snapshot=on; exit; fi
[ -f res/$N.img ] || truncate -s ${MB}M res/$N.img
echo "$ARGS" > res/$N.args
boot make snapshot=off
[ -n "${ONCE:-}" ] || boot ref snapshot=on
