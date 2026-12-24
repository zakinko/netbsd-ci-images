#!/bin/sh
# ubuntu で走る: small.sh <kernel の名前>: stress.sh を狭い fs だけで繰り返す
SIZES='300 240 300 200 300 240 300 200' exec sh ffs-snap/stress.sh $1
