#!/bin/sh
# Removes PulsarAudio.driver and restarts CoreAudio. Asks for an administrator password.
set -eu
sudo rm -rf /Library/Audio/Plug-Ins/HAL/PulsarAudio.driver
sudo killall coreaudiod
echo "Uninstalled."
