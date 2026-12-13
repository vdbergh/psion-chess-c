#!/bin/sh
# Replays the searches recorded by tests/replay.sh (make validate) with the
# harness, with the routines rewritten by hand and with their lifted
# versions only ($PSION_LIFTED_ONLY), logging at each make the move, its
# entry and a hash of memory outside the stack ($PSION_MEMLOG). The logs
# must be the same: the hand-written code has the same effects as the
# lifted code, make by make, over whole searches (functionally: see
# adapter/harness.c, log_make). And each replay with the hand-written
# code must end as the recording did (the check of make validate,
# tests/replay.sh): the registers and memory after the last make, which
# the logs do not see.
#
#   tests/handdiff.sh [--fresh] DIR
#
# DIR holds the recordings (NNN-before.bin, NNN-after.bin, NNN-trace.txt),
# e.g. the "replay" directory of make validate. The recordings are
# replayed in parallel. The lifted code's logs are kept next to them
# (NNN-lifted.LOGVER.log) and used again: the lifted code is the
# reference and does not change while the hand-written code does; give
# --fresh after a change to the lifter or the log.
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
fresh=0
if [ "$1" = "--fresh" ]; then
    fresh=1
    shift
fi
dir=$1
harness=$here/build/psion-harness
logver=v3
jobs=$(nproc 2>/dev/null || echo 4)

n=0
for t in "$dir"/*-trace.txt; do
    p=${t%-trace.txt}
    [ -f "$p-after.bin" ] || continue
    n=$((n + 1))
    echo "$p"
done > "$dir/.handdiff-list"
if [ $n = 0 ]; then
    echo "no recordings in $dir" >&2
    exit 2
fi

# The replays, in parallel: the hand-written ones always, the lifted ones
# when their log is missing.
while read -r p; do
    echo "PSION_MEMLOG=$p-hand.log $harness replay $p > $p-hand.out 2>&1"
    if [ $fresh = 1 ] || [ ! -s "$p-lifted.$logver.log" ]; then
        echo "PSION_MEMLOG=$p-lifted.$logver.log PSION_LIFTED_ONLY=1 $harness replay $p > /dev/null 2>&1"
    fi
done < "$dir/.handdiff-list" |
    xargs -P "$jobs" -I{} sh -c '{} || true'

fail=0
while read -r p; do
    makes=$(wc -l < "$p-lifted.$logver.log")
    ends=$(grep "^make .*expected" "$p-hand.out" || true; "$here/tests/filter_diffs.py" < "$p-hand.out")
    if [ -n "$ends" ]; then
        fail=1
        echo "$(basename "$p"): the replay does not end as recorded:"
        printf '%s\n' "$ends" | head -4
    elif cmp -s "$p-hand.log" "$p-lifted.$logver.log"; then
        echo "$(basename "$p"): same ($makes makes)"
    else
        fail=1
        echo "$(basename "$p"): DIFFERENT ($makes makes); the first difference:"
        diff "$p-lifted.$logver.log" "$p-hand.log" | head -4
    fi
done < "$dir/.handdiff-list"
while read -r p; do
    rm -f "$p-hand.out"
done < "$dir/.handdiff-list"
rm -f "$dir/.handdiff-list"
[ $fail = 0 ] && echo "handdiff: OK" || echo "handdiff: FAILED"
exit $fail
