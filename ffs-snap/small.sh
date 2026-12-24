#!/bin/sh
# ubuntu で走る: small.sh <kernel の名前>: stress.sh を狭い fs だけで繰り返す
SIZES='240 200 240 200 280 200 240 200' exec sh ffs-snap/stress.sh $1
