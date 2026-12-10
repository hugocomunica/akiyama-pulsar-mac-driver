#!/bin/sh
# Builds the driver and packs it into dist/PulsarMacDriver-<version>.zip.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
"$ROOT/build.sh"
VERSION=$(/usr/libexec/PlistBuddy -c 'Print CFBundleShortVersionString' "$ROOT/driver/hal/Info.plist")
NAME="PulsarMacDriver-$VERSION"
OUT="$ROOT/dist/$NAME"
rm -rf "$OUT" "$OUT.zip"
mkdir -p "$OUT"
cp -R "$ROOT/build/PulsarAudio.driver" "$OUT/"
cp "$ROOT/install.sh" "$ROOT/uninstall.sh" "$ROOT/LICENSE" "$OUT/"
cp "$ROOT/driver/hal/LICENSE-Apple-NullAudio.txt" "$OUT/"
cp "$ROOT/docs/INSTALL.txt" "$OUT/"
ditto -c -k --norsrc --noextattr --noqtn --keepParent "$OUT" "$OUT.zip"
shasum -a 256 "$OUT.zip"
