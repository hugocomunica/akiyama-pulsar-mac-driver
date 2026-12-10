#!/bin/sh
# Installs PulsarAudio.driver and restarts CoreAudio. Asks for an administrator password.
# All audio on the Mac stops for a couple of seconds.
set -eu
DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
SRC="$DIR/PulsarAudio.driver"                        # inside the downloaded package
[ -d "$SRC" ] || SRC="$DIR/build/PulsarAudio.driver" # inside the source tree
[ -d "$SRC" ] || { echo "PulsarAudio.driver not found. Run build.sh first."; exit 1; }
DEST=/Library/Audio/Plug-Ins/HAL/PulsarAudio.driver
sudo rm -rf "$DEST"
sudo cp -R "$SRC" "$DEST"
# The driver is not notarized: clear the download mark on the installed copy only.
sudo xattr -dr com.apple.quarantine "$DEST" 2>/dev/null || true
sudo killall coreaudiod
echo "Installed. Connect the Pulsar and look for \"Akiyama Pulsar\" in Audio MIDI Setup."
