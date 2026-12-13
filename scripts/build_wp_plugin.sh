#!/bin/sh
# Packs the Éter Radio WordPress plugin: build/eter-radio-<version>.zip (install it in WordPress: Plugins → Add New → Upload).
# The version is read from the "Version:" line in the plugin header. The folder inside the zip stays "eter-radio"
# (WordPress identifies the plugin by its folder name, so a versioned folder would install as a second plugin).
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
mkdir -p "$ROOT/build"
VERSION="$(sed -n 's/^[[:space:]*]*Version:[[:space:]]*\([0-9][0-9A-Za-z.+-]*\).*/\1/p' "$ROOT/wordpress/eter-radio/eter-radio.php" | head -n 1)"
[ -n "$VERSION" ] || { echo "Cannot read the plugin version from eter-radio.php" >&2; exit 1; }
OUT="$ROOT/build/eter-radio-$VERSION.zip"
rm -f "$ROOT"/build/eter-radio.zip "$ROOT"/build/eter-radio-*.zip
cd "$ROOT/wordpress"
zip -qr "$OUT" eter-radio -x '*/.*'
ls -la "$OUT"
