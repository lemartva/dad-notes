#!/bin/sh
# Host-side unit tests for the hardware-free logic. Run from anywhere.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${TMPDIR:-/tmp}/dad_notes_test"
g++ -std=c++17 -Wall -Wextra -o "$OUT" "$HERE/test_logic.cpp"
"$OUT"
g++ -std=c++17 -Wall -Wextra -I"$HERE/fake" -o "${OUT}_cache" "$HERE/test_cache.cpp"
"${OUT}_cache"
g++ -std=c++17 -Wall -Wextra -o "${OUT}_busy" "$HERE/test_busy.cpp"
"${OUT}_busy"
sh "$HERE/test_ports.sh"
