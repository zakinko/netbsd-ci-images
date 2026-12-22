#!/bin/bash
# A volume of 8G and a partition for acknowledgments: mkdisk.sh IMG DISK
truncate -s $((1 + 8192 + 64 + 1))M $2
printf 'label: gpt\nstart=2048, size=16777216\nstart=16779264, size=131072\n' | /usr/sbin/sfdisk -q $2
dd if=$1 of=$2 bs=1M seek=1 conv=notrunc,sparse status=none
