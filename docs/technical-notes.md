# Technical notes: Akiyama Pulsar

Measured in October and November 2026 on one unit. The full descriptor dump is in [usb-descriptors.txt](usb-descriptors.txt).

## USB protocol

- Device `200c:1033`, USB Audio Class 1.0, five interfaces.
- Interface 0: AudioControl.
- Interface 1, alt 1: playback, isochronous endpoint `0x01`.
- Interface 2, alt 1: capture, isochronous endpoint `0x82`.
- Interfaces 4 (MIDI) and 5 (HID) are not used by the driver.
- Format in both directions: 4 channels, 16-bit PCM, 48,000 Hz only.
- One packet per millisecond, 384 bytes: 48 frames × 4 channels × 2 bytes.
- USB outputs 1/2 feed the Master and 3/4 feed the headphones. This was checked with a channel sweep.

### Why macOS does not show it

The AudioControl header reports `bcdADC` as `0x0101`, while the USB Audio 1.0 specification uses `0x0100`. That is a plausible reason for Apple's class driver to skip the device, but it is not proven.

## Driver design

- `driver/hal/PulsarAudioServerPlugIn.m`: an AudioServerPlugIn derived from Apple's NullAudio sample. It publishes a 4-in/4-out, 48 kHz float device.
- `driver/PulsarUSBSession.m`: the USB engine, on the public `IOUSBHost` user-space API. The plug-in sandbox allows this, so no kernel extension, DriverKit extension or entitlement is needed.
- `driver/PulsarAudioRing.c`: a single-producer, single-consumer ring of 8,192 frames between CoreAudio and USB. It converts between float and 16-bit.

The driver takes interfaces 1 and 2 only while an app is using the device, sets 48 kHz with a standard `SET_CUR` request, and gives the interfaces back when audio stops.

Transfers last 8 ms, with three queued per direction. The first one is scheduled 32 USB frames ahead. If a transfer is too late, it is rescheduled once.

Playback is resampled very slightly to follow the mixer's clock.

Latency has not been measured. The estimate is 24 ms of queued USB transfers plus about 32 ms held in the playback ring.

## Tests so far

- 30 seconds of silent streaming: 1,440,256 frames and no USB failures.
- About 90 seconds in Traktor, loading tracks and moving filters, EQ and tempo: no audible click, no USB failures, no new underruns, and 8 frames dropped (under 0.2 ms).
- Before that test, occasional clicks were reported, and the dropped-frame counter had grown by thousands of frames over several playback periods, without USB failures. A longer session is needed to find the cause.

## Known limits

- The volume and mute controls inherited from Apple's sample are published, but they do not change the audio.
- There is no USB watch, so the device stays listed when the Pulsar is unplugged.
- The drift correction only speeds playback up when the ring is too full. It does not slow it down when the ring runs low.

## Logs

```bash
log stream --predicate 'eventMessage CONTAINS "PULSAR" OR eventMessage CONTAINS "PulsarAudio"'
```

While streaming, the driver logs its counters regularly. `HAL dropped` counts frames lost because the ring was full. `USB underrun` counts frames of silence sent because it was empty. If you hear clicks, these numbers are the most useful part of a report.

## Test tools

`./test.sh` builds them into `build/tools`.

| Tool | What it does |
|---|---|
| `ring-tests` | Checks the ring buffer, no hardware needed |
| `PulsarToneTest` | Plays a quiet tone through the driver. `--silence` sends silence, `--channel-sweep` goes through the outputs one by one, `--seconds N` sets the length (1 to 120) |
| `pulsar_usb_descriptors` | Dumps the USB descriptors |
