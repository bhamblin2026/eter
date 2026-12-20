#!/bin/sh
# Run from an isolated MSYS2 UCRT64 development environment.
# Install the documented build_windows.sh packages first. This reuses build/win
# and the static FFmpeg cache and runs tests without launching the playout app.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
if [ "${MSYSTEM:-}" != UCRT64 ]; then
    echo "Run this script from an MSYS2 UCRT64 shell." >&2
    exit 2
fi

ETER_SCHEDULING_TESTS=ON sh "$ROOT/scripts/build_windows.sh"
ctest --test-dir "$ROOT/build/win" --output-on-failure -R '^schedule_(clock_qt|precision|timing)_test$'
