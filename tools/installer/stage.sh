#!/bin/sh
# Stage the built QNX payload into the installer's embedded payload/ directory.
# Run after native/build-fueldeck.sh (binaries) and tools/make_fueldeck.py (layout),
# and before `go build`. The Go installer embeds payload/ via //go:embed.
set -eu
cd "$(dirname "$0")"
root=../../native
rm -rf payload
mkdir -p payload/FuelDeck payload/tools
cp "$root/manifests/FuelDeck.manifest" "$root/manifests/FuelDeck.xml" \
   "$root/manifests/FuelDeck_ALL_Images.zip" \
   "$root/out/libFuelDeck.so" "$root/out/fueldeck-collector-qnx" payload/FuelDeck/
cp "$root/out/gaugedeck-fileops" payload/tools/
echo "staged payload:"
find payload -type f
