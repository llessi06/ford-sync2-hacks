#!/usr/bin/env bash
set -e

if [ "$#" -eq 1 ] && [ "$1" = --extension ]; then
    cd "$(dirname "$0")"
    arm-mingw32ce-gcc -O2 -march=armv4t -Wall -Wextra -I../common -DVNI_EXTENSION \
        -shared -static-libgcc -Wl,--major-subsystem-version,6 vni_proxy.c ../common/cluster_nav.c \
        -o S2HNavTrial.dll
    arm-mingw32ce-strip S2HNavTrial.dll
    exit
fi

if [ "$#" -ne 1 ]; then
    echo "Usage: $0 --extension | path/to/stock/VNISending.dll" >&2
    exit 2
fi

stock="$(realpath "$1")"
cd "$(dirname "$0")"
build=.generated

"${PYTHON:-python3}" generate_exports.py "$stock" --output "$build"
arm-mingw32ce-gcc -O2 -march=armv4t -Wall -Wextra -I../common -I"$build" \
    -shared -static-libgcc -Wl,--major-subsystem-version,6 vni_proxy.c ../common/cluster_nav.c \
    "$build/thunks.S" "$build/vni.def" \
    -o "$build/VNISending.dll"
arm-mingw32ce-strip "$build/VNISending.dll"
"${PYTHON:-python3}" generate_exports.py "$stock" --verify "$build/VNISending.dll"
cp "$build/VNISending.dll" VNISending.dll
