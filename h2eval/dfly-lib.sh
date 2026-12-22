# On DragonFly.
py=$(command -v python3 || ls /usr/local/bin/python3.* 2>/dev/null | grep -v config | head -1)
W=/var/h2; mkdir -p $W /mnt/a
man() { $py $h/manifest.py make $1 > $2; }
unz() { zstd -q -dc $1 | dd of=$2 bs=1m conv=sparse 2>/dev/null; }
