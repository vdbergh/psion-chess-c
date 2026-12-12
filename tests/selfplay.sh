#!/bin/sh
# Record a self-play game with the reference and check every search of
# it with the port (see tests/selfplay.py and psion-harness game).
#
#   tests/selfplay.sh DIR [selfplay.py options]
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
dir=$1
shift
python3 "$here/tests/selfplay.py" "$dir" "$@" > "$dir.moves.txt"
"$here/build/psion-harness" game "$dir/script.uci" "$dir"
