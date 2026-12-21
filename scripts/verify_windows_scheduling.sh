#!/bin/sh
# Run in an isolated MSYS2 UCRT64 development environment with the packages in build_windows.sh and MSYS2 python.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
if [ "${MSYSTEM:-}" != UCRT64 ]; then
    echo "Run this script from an MSYS2 UCRT64 shell." >&2
    exit 2
fi
for tool in cmake ninja ctest g++ git make nasm cygpath timeout python3 pacman zip; do
    if ! command -v "$tool" >/dev/null; then
        echo "Required UCRT64 tool missing: $tool (see scripts/build_windows.sh)." >&2
        exit 2
    fi
done
for package in lame mpg123 libvorbis libogg libsodium libmariadbclient; do
    name="mingw-w64-ucrt-x86_64-$package"
    if ! pacman -Q "$name" >/dev/null 2>&1; then
        echo "Required UCRT64 package missing: $name. Approve and install prerequisites before retrying." >&2
        exit 2
    fi
done
QT_PLUGINS="${MINGW_PREFIX:-/ucrt64}/share/qt6/plugins"
for plugin in platforms/qoffscreen.dll sqldrivers/qsqlite.dll; do
    if [ ! -f "$QT_PLUGINS/$plugin" ]; then
        echo "Required Qt6 development plugin missing: $plugin." >&2
        exit 2
    fi
done
export QT_PLUGIN_PATH="$(cygpath -m "$QT_PLUGINS")"
export QT_QPA_PLATFORM=offscreen

ETER_NO_PACKAGE_INSTALL=1 ETER_SCHEDULING_TESTS=ON sh "$ROOT/scripts/build_windows.sh"
ctest --test-dir "$ROOT/build/win" --output-on-failure -R '^(schedule_(clock_qt|precision|timing|checkpoint_qt|broadcast)|remote_snapshot)_test$'
python3 "$ROOT/tests/playlist_recovery_sql.py"
ETER_RCTL_UNIT=1 timeout 35s "$ROOT/build/win/eter.exe"
work="$(mktemp -d "$ROOT/build/win/eter-playout-fixture.XXXXXX")"
trap 'rm -f "$work/archive.wav" "$work/marker.wav" "$work/protected-playout.sqlite" "$work/protected-playout.sqlite-wal" "$work/protected-playout.sqlite-shm" "$work/protected-playout.sqlite.lock" "$work/protected-playout.sqlite.playout-v1.json"; rmdir "$work" 2>/dev/null || :' EXIT
db="$(cygpath -m "$work/protected-playout.sqlite")"
status=0
timeout 35s "$ROOT/build/win/eter.exe" --protected-playout-test seed --db "$db" || status=$?
if [ "$status" -ne 42 ]; then
    echo "Protected playout checkpoint phase exited $status; expected simulated termination (42)." >&2
    exit 1
fi
timeout 35s "$ROOT/build/win/eter.exe" --protected-playout-test recover --db "$db"
