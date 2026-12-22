kldload vn 2>/dev/null
for i in 1 2 3; do pkg install -y zstd python3 && break; pkg update -f; sleep 20; done
command -v python3 || pkg install -y python311 || pkg install -y python312
command -v zstd || exit 1
df -h; uname -a; sysctl hw.physmem
