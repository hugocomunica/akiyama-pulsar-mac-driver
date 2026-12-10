#!/bin/sh
# Builds build/PulsarAudio.driver: universal (Apple silicon + Intel), ad hoc signed.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
B="$ROOT/build/PulsarAudio.driver"
rm -rf "$B"
mkdir -p "$B/Contents/MacOS" "$B/Contents/Resources"
cp "$ROOT/driver/hal/Info.plist" "$B/Contents/Info.plist"
cp "$ROOT/LICENSE" "$ROOT/driver/hal/LICENSE-Apple-NullAudio.txt" "$B/Contents/Resources/"
clang -bundle -arch arm64 -arch x86_64 -fobjc-arc -fblocks -mmacosx-version-min=12.0 \
    -framework CoreAudio -framework Foundation -framework IOKit \
    -framework IOUSBHost -framework CoreFoundation \
    "$ROOT/driver/hal/PulsarAudioServerPlugIn.m" \
    "$ROOT/driver/PulsarUSBSession.m" \
    "$ROOT/driver/PulsarAudioRing.c" \
    -o "$B/Contents/MacOS/PulsarAudio"
codesign --force --sign - "$B"
echo "Built: $B"
