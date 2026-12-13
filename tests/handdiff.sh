#!/bin/sh
# Replays the searches recorded by tests/replay.sh (make validate) twice
# with the harness: once with the routines rewritten by hand, once with
# their lifted versions only ($PSION_LIFTED_ONLY), logging at each make
# the registers and a hash of all of memory ($PSION_MEMLOG). The logs
# must be the same: the hand-written code leaves memory, the registers
# and the flags as the lifted code does, make by make, over whole
# searches. This also covers what the check of each call cannot: the
# search, whose calls reach the clock and the keyboard (docs/lifter.md).
#
#   tests/handdiff.sh DIR
#
# DIR holds the recordings (NNN-before.bin, NNN-after.bin,
# NNN-trace.txt), e.g. the "replay" directory of make validate.
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
dir=$1
harness=$here/build/psion-harness
fail=0
n=0
for t in "$dir"/*-trace.txt; do
    p=${t%-trace.txt}
    [ -f "$p-after.bin" ] || continue
    PSION_MEMLOG=$p-hand.log "$harness" replay "$p" > /dev/null 2>&1 || true
    PSION_MEMLOG=$p-lifted.log PSION_LIFTED_ONLY=1 "$harness" replay "$p" > /dev/null 2>&1 || true
    makes=$(wc -l < "$p-lifted.log")
    if cmp -s "$p-hand.log" "$p-lifted.log"; then
        echo "$(basename "$p"): same ($makes makes)"
    else
        fail=1
        echo "$(basename "$p"): DIFFERENT ($makes makes); the first difference:"
        diff "$p-lifted.log" "$p-hand.log" | head -4
    fi
    n=$((n + 1))
done
if [ $n = 0 ]; then
    echo "no recordings in $dir" >&2
    exit 2
fi
[ $fail = 0 ] && echo "handdiff: OK" || echo "handdiff: FAILED"
exit $fail
