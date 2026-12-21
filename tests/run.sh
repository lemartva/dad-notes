#!/bin/sh
# Host-side unit tests for the hardware-free logic. Run from anywhere.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${TMPDIR:-/tmp}/dad_notes_test"
g++ -std=c++17 -Wall -Wextra -o "$OUT" "$HERE/test_logic.cpp"
"$OUT"
sh "$HERE/test_ports.sh"
