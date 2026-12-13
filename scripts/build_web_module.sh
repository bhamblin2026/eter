#!/bin/sh
# Packs the universal Éter Web module: build/eter-web-<version>.zip (upload the eter-web folder to any PHP web host).
# The version is read from ETER_WEB_VERSION in lib/core.php; the folder inside the zip stays "eter-web".
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
mkdir -p "$ROOT/build"
VERSION="$(sed -n "s/^const ETER_WEB_VERSION = '\([^']*\)';.*/\1/p" "$ROOT/web/eter-web/lib/core.php" | head -n 1)"
[ -n "$VERSION" ] || { echo "Cannot read ETER_WEB_VERSION from lib/core.php" >&2; exit 1; }
OUT="$ROOT/build/eter-web-$VERSION.zip"
rm -f "$ROOT"/build/eter-web.zip "$ROOT"/build/eter-web-*.zip
cd "$ROOT/web"
# The data folder ships empty (only its protection files); the settings and the key are created on the first visit.
zip -qr "$OUT" eter-web -x 'eter-web/data/*.php' 'eter-web/data/.lock' 'eter-web/data/*.tmp'
ls -la "$OUT"
