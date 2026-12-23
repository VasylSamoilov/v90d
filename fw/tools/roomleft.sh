#!/bin/sh
# How much of its partition each system image leaves free (base: 0x300000
# less the stock header; mkgsfw.py refuses one that does not fit). The same
# sources give a size some hundreds of octets off from build to build
# (refs/dvf9919-facts.md), so a little room left is said aloud before it is
# none: the next release would fail at the very end of its build.
#   tools/roomleft.sh IMAGE...
max=3145216; warn=8192
for f; do
    n=$(($(wc -c < "$f"))) || exit 1
    echo "$(basename "$f"): $n octets, $((max - n)) left"
    [ $((max - n)) -ge $warn ] || echo "WARNING: $(basename "$f") has less than $warn octets of room left"
done
