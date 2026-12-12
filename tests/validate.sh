#!/bin/sh
# The validation of the port against psion-uci (make validate). Needs the
# reference, psion-uci with validation/reference.patch (make ref), and
# Psion's files ($PSION_DIR, by default psion-uci's data directory).
#
#   1. unit tests of the adapter's chess logic (make check)
#   2. the lifter: searches recorded in psion-uci, replayed from its
#      memory (tests/replay.sh, docs/lifter.md)
#   3. the game loop: self-play games recorded in psion-uci, played with
#      the harness's game layer (tests/selfplay.sh, docs/harness.md)
#   4. the program: one UCI session in both, make by make
#      (tests/validate_uci.py, docs/uci.md)
#   5. the info lines up to depth 6 against psion-uci (tests/compare_depth.py)
#   6. psion-uci's UCI integration tests, run against the port
#      (tests/uci_test.py)
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
: "${PSION_DIR:=$here/../PSION/psion-uci/data}"
export PSION_DIR
ref=$here/ref/psion-uci/psion
if [ ! -x "$ref" ]; then
    echo "The reference is missing: make ref" >&2
    exit 1
fi
if [ ! -x "$here/build/psion-harness" ] || [ ! -x "$here/psion" ]; then
    echo "psion or the harness is missing: make all harness" >&2
    exit 1
fi
dir=$(mktemp -d "${TMPDIR:-/tmp}/psion-validate.XXXXXX")
fail=0
step() {
    echo "== $1"
    shift
    if "$@"; then
        echo "-- ok"
    else
        echo "-- FAILED"
        fail=1
    fi
}
step "unit tests" make -C "$here" -s check
step "lifter: replayed searches" "$here/tests/replay.sh" "$here/tests/positions.uci" "$dir/replay"
step "game loop: self-play from 1.a4 h5" "$here/tests/selfplay.sh" "$dir/game1" --plies 16 --movetime 500 --moves a2a4 h7h5
step "game loop: self-play from 1.e4 (book)" "$here/tests/selfplay.sh" "$dir/game2" --plies 20 --movetime 500
step "program: one UCI session, make by make" python3 "$here/tests/validate_uci.py" --reference "$ref" --port "$here/psion" --keep "$dir/uci"
step "info lines up to depth 6" python3 "$here/tests/compare_depth.py" "$ref" "$here/psion" --depth 6
step "UCI integration tests" python3 -I "$here/tests/uci_test.py" "$here/psion"
echo "recordings in $dir"
if [ $fail = 0 ]; then
    echo "VALIDATION PASSED"
else
    echo "VALIDATION FAILED"
fi
exit $fail
