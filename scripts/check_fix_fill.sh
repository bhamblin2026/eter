#!/bin/sh
# A fix pont előtti kitöltés szabályának ellenőrzése (0.137.1). MINDEN kiadás előtt le kell futtatni, és hibátlannak kell lennie.
# Használat: sh scripts/check_fix_fill.sh [az eter program útvonala]
BIN=$(realpath "${1:-build/release/eter}")
T=$(mktemp -d)
mkdir -p "$T/home/.config/Eter" "$T/hang"
printf '[ui]\nlanguage=hu\n[wizard]\ndone=true\n' > "$T/home/.config/Eter/Eter.conf"
HOME="$T/home" ETER_NO_WIZARD=1 QT_QPA_PLATFORM=offscreen ETER_FIXFILL_TEST="$T/hang" timeout 300 "$BIN" --backend null
R=$?
rm -r "$T"
exit $R
