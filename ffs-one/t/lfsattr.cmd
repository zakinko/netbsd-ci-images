# lfsattr.cmd: attributes on LFS. CASE stop: stop, enable and disable without a start; start: attribute files, some removed, and many;
# keep: after a refused umount or update to read-only
old
get() { echo "R get $(getextattr -q user md5 k/a 2>&1) flag $(mount | grep -c ' /w/k .*extattr')"; }
new() { dd if=/dev/zero of=t.img bs=1m count=0 seek=64 2> /dev/null; vnconfig -c vnd0 t.img; newfs_lfs -F -s 131072 /dev/rvnd0d > /dev/null 2>&1; mount_lfs -n /dev/vnd0d /w/k; mkdir -p k/.attribute/user k/.attribute/system; }
init() { extattrctl initattr -p /w/k 16 /w/k/.attribute/user/$1; }
end() { umount k; echo "R umount $?"; fsck_lfs -n -f /dev/rvnd0d > o 2>&1; echo "R fsck $?"; vnconfig -u vnd0; rm -f t.img; }
mkdir -p k; case $CASE in
stop) new; extattrctl stop /w/k; echo "R stop $?"; end;;
enable) new; init md5; extattrctl enable /w/k user md5 /w/k/.attribute/user/md5; echo "R enable $?"; extattrctl disable /w/k user md5; echo "R disable $?"; end;;
start) new; for n in md5 n1 n2 n3; do init $n; done; rm k/.attribute/user/n1 k/.attribute/user/n3; echo a > k/a; extattrctl start /w/k; echo "R start $?"; for n in md5 n2; do setextattr user $n v$n k/a; echo "R get $n $(getextattr -q user $n k/a)"; done; extattrctl stop /w/k; echo "R stop $?"; i=0; while [ $i -lt 40 ]; do init long_name_of_an_attribute_$i; i=$((i + 1)); done; extattrctl start /w/k; echo "R start with 42 files $?"; setextattr user long_name_of_an_attribute_39 x k/a; echo "R get $(getextattr -q user long_name_of_an_attribute_39 k/a)"; end;;
keep) for c in "umount none" "umount open" "ro none" "ro open" "optumount open" "optro open" "optro none"; do set -- $c; echo "R ==== $1 $2"; new; init md5; echo a > k/a
E=; case $1 in opt*) umount k; E=extattr,; mount_lfs -n -o extattr /dev/vnd0d /w/k; echo "R mount $?";; *) extattrctl start /w/k; echo "R start $?";; esac; setextattr user md5 hello k/a; get
[ $2 = none ] || exec 3>> k/a; case $1 in *umount) umount k;; *) mount_lfs -n -o ${E}update,rdonly /dev/vnd0d /w/k;; esac; echo "R $1 $?"; mount | grep ' /w/k ' | sed 's/^/R /'; [ "$c" = "umount none" ] || get; exec 3>&-; end; done;;
esac
