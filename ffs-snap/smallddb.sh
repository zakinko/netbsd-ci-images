#!/bin/sh
# ubuntu で走る: smallddb.sh <kernel の名前>: small.sh が終わらない時に、どこで止まっているかを ddb で見る
SIZES='240 300 240 200' DDB=240 exec sh ffs-snap/stress.sh $1
