# watch: WT 秒たっても終わらなければ、LFS の thread が待っている所を console に出す
watch() {
	# 終わらないときは、待っている所を出す
	( sleep ${WT:-60}; echo "T stuck"; ps -axlww | grep -vE ' \[system\]|DK '; sysctl vfs.lfs.stats; dumplfs -i /dev/rld1d 2>/dev/null | head -150 | grep -E 'avail|bfree|nclean|resvseg|minfreeseg'
	  for q in $(ps -axo pid,stat | awk '$2 ~ /^D/ && $1 > 0 {print $1}'); do echo "T bt $q"; echo "bt/t 0t$q" | timeout 20 crash; done
	  echo ps | timeout 20 crash | grep -iE 'lfs|sync|PID' ; lfs=$(echo ps | timeout 20 crash | awk '/lfs|ioflush/ {print $0}' | grep -oE 'ffff[0-9a-f]{12}'); for a in $lfs; do echo "T bt $a"; echo "bt/a $a" | timeout 20 crash; done; echo CRASHNOW ) > /dev/console 2>&1 & W=$!
}
