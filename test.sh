#!/bin/sh
# Builds and runs the ring buffer tests (no hardware needed) and builds the test tools.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
OUT="$ROOT/build/tools"
mkdir -p "$OUT"
clang -Wall -Wextra "$ROOT/driver/tests/PulsarAudioRingTests.c" "$ROOT/driver/PulsarAudioRing.c" -o "$OUT/ring-tests"
"$OUT/ring-tests"
clang -Wall -Wextra -framework CoreAudio -framework AudioToolbox -framework CoreFoundation \
    "$ROOT/tools/PulsarToneTest.c" -o "$OUT/PulsarToneTest"
clang -Wall -fobjc-arc -framework Foundation -framework IOKit -framework IOUSBHost \
    "$ROOT/tools/pulsar_usb_descriptors.m" -o "$OUT/pulsar_usb_descriptors"
echo "Tools: $OUT"
