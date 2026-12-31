#!/bin/sh
# macOS csomag (Apple Silicon és Intel): Eter.app egy .dmg lemezképben (build/Eter-<verzió>-macos-<arm64|x86_64>.dmg).
# A gép saját architektúrájára fordít (uname -m).
#
# Előfeltételek (Homebrew):  brew install cmake ninja qt lame libvorbis libogg mpg123 libsodium nasm
# (a nasm csak Intelen kell az FFmpeghez)
# (a GitHub Actions a hivatalos Qt-t használja, lásd .github/workflows/build.yml)
# és a statikus FFmpeg:       sh scripts/build_ffmpeg.sh
#
# A csomag nincs Apple fejlesztői tanúsítvánnyal aláírva (csak helyi, „ad-hoc” aláírás), ezért az első indításnál a
# macOS figyelmeztet: Finderben jobb klikk az Éteren → Megnyitás → Megnyitás (lásd README, macOS).
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$ROOT/build/mac"
ARCH="$(uname -m)"   # arm64 (Apple Silicon) vagy x86_64 (Intel)
case "$ARCH" in arm64|x86_64) ;; *) echo "Ismeretlen architektúra: $ARCH" >&2; exit 1 ;; esac
# A Qt helye: QT_PREFIX, vagy a GitHub Actions Qt-telepítőjéé (QT_ROOT_DIR), vagy a Homebrew-é.
QT_PREFIX="${QT_PREFIX:-${QT_ROOT_DIR:-$(brew --prefix qt)}}"
export MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-14.0}"   # macOS 14 (Sonoma) vagy újabb
VERSION="$(sed -n 's/^project(eter VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
mkdir -p "$BUILD"

# Az ikon (.icns) a program saját rajzából: a CMake az alkalmazáscsomag Resources mappájába teszi.
if [ ! -f "$BUILD/eter.icns" ]; then
    # Először ikon nélkül kell egy futtatható program, ami az ikont kirajzolja.
    cmake -S "$ROOT" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT_PREFIX" \
          -DCMAKE_OSX_ARCHITECTURES="$ARCH" -DCMAKE_OSX_DEPLOYMENT_TARGET="$MACOSX_DEPLOYMENT_TARGET"
    cmake --build "$BUILD"
    ICONSET="$BUILD/eter.iconset"
    rm -rf "$ICONSET"
    mkdir -p "$ICONSET"
    for s in 16 32 128 256 512; do
        d=$((s * 2))
        ETER_ICON_SIZE=$s QT_QPA_PLATFORM=offscreen "$BUILD/eter.app/Contents/MacOS/eter" --write-icon "$ICONSET/icon_${s}x${s}.png"
        ETER_ICON_SIZE=$d QT_QPA_PLATFORM=offscreen "$BUILD/eter.app/Contents/MacOS/eter" --write-icon "$ICONSET/icon_${s}x${s}@2x.png"
    done
    iconutil -c icns "$ICONSET" -o "$BUILD/eter.icns"
fi

cmake -S "$ROOT" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT_PREFIX" -DCMAKE_OSX_ARCHITECTURES="$ARCH" -DCMAKE_OSX_DEPLOYMENT_TARGET="$MACOSX_DEPLOYMENT_TARGET"
cmake --build "$BUILD"

# A csomag: Eter.app a Qt könyvtáraival és bővítményeivel (macdeployqt), helyi aláírással.
STAGE="$BUILD/dmg"
rm -rf "$STAGE"
mkdir -p "$STAGE"
cp -R "$BUILD/eter.app" "$STAGE/Eter.app"
"$QT_PREFIX/bin/macdeployqt" "$STAGE/Eter.app" -always-overwrite
# Apple Siliconon (és újabb macOS-en Intelen is) minden programnak aláírtnak kell lennie: tanúsítvány nélkül „ad-hoc” aláírás (-s -).
codesign --force --deep --sign - "$STAGE/Eter.app"
codesign --verify --deep --strict "$STAGE/Eter.app"
ln -s /Applications "$STAGE/Applications"
cp "$ROOT/packaging/macos-README.txt" "$STAGE/Olvass el - Read me.txt"

DMG="$ROOT/build/Eter-$VERSION-macos-$ARCH.dmg"
rm -f "$DMG"
# A hdiutil időnként „Resource busy” hibával áll le (a rendszer, például a Spotlight épp olvassa a lemezképet): ilyenkor újra.
try=1
until hdiutil create -volname "Éter $VERSION" -srcfolder "$STAGE" -ov -format UDZO "$DMG"; do
    if [ "$try" -ge 8 ]; then
        echo "A lemezkép $try próbára sem készült el." >&2
        exit 1
    fi
    echo "A lemezkép nem készült el ($try. próba), újra $((try * 5)) másodperc múlva."
    sleep $((try * 5))
    try=$((try + 1))
done
echo "Kész: $DMG"
