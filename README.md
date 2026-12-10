# Akiyama Pulsar driver for macOS

**English** · [Español](README.es.md)

<p align="center">
  <img src="docs/images/akiyama-pulsar.webp" alt="Akiyama Pulsar DJ controller" width="400">
  <img src="docs/images/akiyama-pulsar-top.webp" alt="Akiyama Pulsar seen from above" width="400">
</p>

**Made by [Hugo Alfaro](https://github.com/hugocomunica) with [ChatGPT (Codex)](https://openai.com/codex/).**

An open source CoreAudio driver for the **Akiyama Pulsar**, a DJ controller with a built-in 4-in/4-out USB sound card that macOS does not recognize as an audio device. With the driver, Traktor and other apps can play through its Master and headphone outputs.

> **Only for the Akiyama Pulsar.** To check yours, open System Information > USB: the vendor ID must be `0x200c` and the product ID `0x1033`.

## Features

- 4 inputs and 4 outputs, 16-bit, 48 kHz.
- Master and headphones on separate outputs, so you can cue tracks.
- Appears as "Akiyama Pulsar" in Audio MIDI Setup and audio apps.
- Uses only the audio part of the Pulsar. The MIDI and HID parts stay with macOS and your DJ app.
- Runs in user space: no kernel extension and no changes to the security settings of the Mac.

## Status: experimental

This is the first public version, developed and tested with a single Pulsar. The 0.1.0 package was built from the same code that was tested, with new internal identifiers, but this exact package has not been tried with the mixer yet. **Reports from other owners are very welcome**.

| | Status |
|---|---|
| Playback at 48 kHz | Works with Traktor on an Apple silicon Mac, Master and headphones |
| Clicks | Occasional clicks were reported and the cause is not confirmed. None were heard in a later 90-second test |
| Long sessions | Not verified. Do not rely on it for a live set yet |
| Recording (inputs) | The channels are there, but the quality has not been checked |
| Volume and mute from the Mac | Shown, but they have no effect. Use the knobs on the mixer |
| Unplugging | "Akiyama Pulsar" stays in the device list even when the mixer is not connected |
| Intel Macs | The driver is built for Intel, but has never been tested on one |
| macOS versions | Built for macOS 12 or later, tested only on the version of the development Mac |
| 44.1 kHz | Not supported, the Pulsar only offers 48 kHz |

## Install

1. Download the `.zip` from the [releases page](https://github.com/hugocomunica/akiyama-pulsar-mac-driver/releases) and open it. The same file works for Apple silicon and Intel.
2. Close Traktor and any other audio app.
3. Open Terminal, type `sh ` (with a space), drag `install.sh` onto the window and press Return.
4. Enter your Mac password. All sound stops for a couple of seconds while CoreAudio restarts.
5. Connect the Pulsar and open Audio MIDI Setup. "Akiyama Pulsar" should be listed with 4 inputs and 4 outputs at 48,000 Hz.

The driver is not notarized by Apple (that requires a paid developer account), so [`install.sh`](install.sh) clears the download mark on the installed copy. The script is short, so you can read it first, or build the driver yourself.

To remove it, do the same with `uninstall.sh`.

## Set up Traktor

1. In Preferences > Audio Setup, choose **Akiyama Pulsar**.
2. In Output Routing, set:

| Traktor output | Pulsar outputs | Where it sounds |
|---|---|---|
| Output Master L/R | 1 and 2 | Master |
| Output Monitor L/R | 3 and 4 | Headphones |

Start with the volume low. Other DJ apps need the same routing: Master on 1/2 and headphones on 3/4.

The driver only handles audio. To map the knobs and buttons you need a MIDI mapping for your app. For Mixxx there is [one by dennisdebel](https://github.com/dennisdebel/Akiyama_Pulsar_Mapping), not tested with this driver.

## If it does not appear

- Check that the driver is at `/Library/Audio/Plug-Ins/HAL/PulsarAudio.driver`.
- Restart the Mac and look in Audio MIDI Setup again.
- Check that your Mac has macOS 12 or later.

If it appears but there is no sound, check the cable, the routing above and that the app is set to 48 kHz. The [technical notes](docs/technical-notes.md#logs) explain how to read the driver log. Then [open an issue](https://github.com/hugocomunica/akiyama-pulsar-mac-driver/issues) with what you see.

## Build from source

You need the Xcode Command Line Tools (`xcode-select --install`). Xcode is not required.

```bash
git clone https://github.com/hugocomunica/akiyama-pulsar-mac-driver.git
cd akiyama-pulsar-mac-driver
./build.sh
./install.sh
```

`./test.sh` runs the buffer tests, which need no hardware, and builds the test tools. The [technical notes](docs/technical-notes.md) cover the USB protocol and the design.

## Credits

Created by [Hugo Alfaro](https://github.com/hugocomunica). The driver was developed with [ChatGPT (Codex)](https://openai.com/codex/). [Claude](https://claude.com/claude-code) only helped prepare this repository: documentation, packaging and scripts.

The plug-in is derived from Apple's NullAudio sample.

## License

[MIT](LICENSE). The parts derived from Apple's sample keep [their own license](driver/hal/LICENSE-Apple-NullAudio.txt). The product photos belong to their owner and are not covered by the MIT license.

Independent project, not affiliated with or endorsed by Akiyama. Akiyama, Traktor and other names belong to their owners and are used only to identify the products.
