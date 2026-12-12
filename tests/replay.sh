#!/bin/sh
# Record searches with the reference (psion-uci with
# validation/reference.patch, built in ref/psion-uci) and replay each
# with the lifted engine.
#
#   tests/replay.sh UCI-COMMANDS-FILE [DIR]
#
# The file holds UCI commands, one per line; a line "sleep N" waits N
# seconds. The recordings go to DIR (default: a new temporary
# directory). Psion's files are taken from $PSION_DIR, by default
# psion-uci's data directory.
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
cmds=$1
dir=${2:-$(mktemp -d)}
mkdir -p "$dir"
: "${PSION_DIR:=$here/../PSION/psion-uci/data}"
export PSION_DIR

while IFS= read -r line; do
    case $line in
        sleep\ *) sleep "${line#sleep }" ;;
        *) printf '%s\n' "$line" ;;
    esac
done < "$cmds" |
    PSION_CORE=normal PSION_SNAP=$dir "$here/ref/psion-uci/psion" \
    > "$dir/uci.log" 2>&1

fail=0
for t in "$dir"/*-trace.txt; do
    n=${t%-trace.txt}
    [ -f "$n-after.bin" ] || continue
    if out=$("$here/build/psion-harness" replay "$n" 2>&1); then
        :
    fi
    makes=$(printf '%s\n' "$out" | sed -n 's/^makes \([0-9]*\) (recorded \([0-9]*\)).*/\1 \2/p')
    diffs=$(printf '%s\n' "$out" | "$here/tests/filter_diffs.py")
    if printf '%s\n' "$out" | grep -q "^make .*expected" || [ -n "$diffs" ]; then
        fail=1
        echo "$(basename "$n"): FAIL (makes $makes)"
        printf '%s\n' "$out" | grep "^make " || true
        printf '%s\n' "$diffs"
    else
        echo "$(basename "$n"): ok (makes $makes)"
    fi
done
echo "recordings in $dir"
exit $fail
