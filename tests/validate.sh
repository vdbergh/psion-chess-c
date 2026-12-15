#!/bin/sh
# The validation of the port against psion-uci (make validate). Needs the
# reference, psion-uci with validation/reference.patch (make ref), and
# Psion's files ($PSION_DIR, by default psion-uci's data directory).
#
#   1. unit tests of the adapter's chess logic (make check)
#   2. the program: one UCI session in both, make by make
#      (tests/validate_uci.py, docs/uci.md)
#   3. the info lines up to depth 6 against psion-uci (tests/compare_depth.py)
#   4. psion-uci's UCI integration tests, run against the port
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
if [ ! -x "$here/psion" ]; then
    echo "psion is missing: make" >&2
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
