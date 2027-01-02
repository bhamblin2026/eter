#!/bin/sh
# A fix pont előtti kitöltés szabályának (0.137.1) és az automatikus csere korlátjának (0.166.1) ellenőrzése.
# MINDEN kiadás előtt le kell futtatni, és mindkét sornak hibátlannak kell lennie (kilépési kód 0).
# Használat: sh scripts/check_fix_fill.sh [az eter program útvonala]
BIN=$(realpath "${1:-build/release/eter}")
R=0
for TEST in ETER_FIXFILL_TEST ETER_AUTOSWAP_TEST; do
    T=$(mktemp -d)
    mkdir -p "$T/home/.config/Eter" "$T/hang"
    printf '[ui]\nlanguage=hu\n[wizard]\ndone=true\n' > "$T/home/.config/Eter/Eter.conf"
    env HOME="$T/home" ETER_NO_WIZARD=1 QT_QPA_PLATFORM=offscreen "$TEST=$T/hang" timeout 300 "$BIN" --backend null || R=1
    rm -r "$T"
done
exit $R
