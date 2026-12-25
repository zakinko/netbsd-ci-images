# openrmold の後で、誰が buffer を使用中にしていたか
sh $(dirname $0)/openrmold.sh "$@"
dmesg | grep busyckp | sort | uniq -c | sort -rn | head -20 | sed 's/^/T busy /' > /dev/console
