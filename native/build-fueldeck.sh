#!/bin/sh
# Build the FuelDeck QNX ARM payload: the plugin (libFuelDeck.so), the collector
# worker, and the gaugedeck-fileops install helper. Needs QNX SDP 6.5 + GCC 4.4.2
# (qcc). Framework symbols are satisfied by stubs generated from the committed
# fingerprint; the real framework resolves at dlopen on the head unit.
set -eu
cd "$(dirname "$0")"
export QNX_HOST="${QNX_HOST:-/opt/qnx650/host/linux/x86}"
export QNX_TARGET="${QNX_TARGET:-/opt/qnx650/target/qnx6}"
export QNX_CONFIGURATION="${QNX_CONFIGURATION:-/etc/qnx}"
export PATH="$QNX_HOST/usr/bin:$PATH"
mkdir -p out frameworks

c() { qcc -V4.4.2,gcc_ntoarmv7le -Wc,-std=c99 -Wall -Wextra -Werror "$@"; }
cxx() { qcc -V4.4.2,gcc_ntoarmv7le_gpp -lang-c++ -Wc,-std=gnu++98 -Wall -Wextra -Werror "$@"; }

# Framework link stubs from the committed symbol fingerprint (no car libs needed).
python3 make_framework_stubs.py --fingerprint framework-fingerprint.json --out-dir frameworks >/dev/null
for n in AppFramework CoreFramework; do
    qcc -V4.4.2,gcc_ntoarmv7le_gpp -shared -fPIC -Wl,-soname,lib$n.A.so -o frameworks/lib$n.A.so frameworks/stub_lib$n.A.c
done

c -Isrc/common -O2 -fPIC -c src/common/gauge_core.c -o out/core.o
worker() { c -Isrc/common -Isrc/ipc -Isrc/workers -O2 "$@" src/common/diag_link.c src/common/most/*.c -Lout -lm -lsocket; }
worker src/workers/fuel_deck_worker.c out/core.o -o out/fueldeck-collector-qnx
cxx -Isrc/common -Isrc/ipc -Isdk -O2 -fno-exceptions -fPIC -shared src/plugins/fuel_deck.cpp out/core.o \
    frameworks/libAppFramework.A.so frameworks/libCoreFramework.A.so -Lout -lm -lsocket \
    -Wl,--allow-shlib-undefined -Wl,-soname,libFuelDeck.so -o out/libFuelDeck.so

# Install helper (statically linked ARM, runs on the head unit during install/uninstall).
c -O2 -static fileops.c -o out/gaugedeck-fileops

echo "=== BUILD_OK ==="
file out/fueldeck-collector-qnx out/libFuelDeck.so out/gaugedeck-fileops
