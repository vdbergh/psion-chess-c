#!/bin/sh
# See tests/handcheck.py.
exec python3 -I "$(dirname "$0")/handcheck.py" "$@"
