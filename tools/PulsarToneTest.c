#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    UInt64 frame;
    UInt64 callbackCount;
    UInt64 totalFrames;
    double amplitude;
    int channelSweep;
} ToneState;

static OSStatus renderTone(void *refCon,
                           AudioUnitRenderActionFlags *flags,
                           const AudioTimeStamp *timeStamp,
                           UInt32 bus,
                           UInt32 frameCount,
                           AudioBufferList *ioData) {
    (void)flags;
    (void)timeStamp;
    (void)bus;
    ToneState *state = (ToneState *)refCon;
    const double sampleRate = 48000.0;

    for (UInt32 bufferIndex = 0; bufferIndex < ioData->mNumberBuffers; ++bufferIndex) {
        AudioBuffer *buffer = &ioData->mBuffers[bufferIndex];
        UInt32 channels = buffer->mNumberChannels;
        Float32 *samples = (Float32 *)buffer->mData;
        if (!samples || channels == 0) continue;
        UInt32 availableFrames = buffer->mDataByteSize / (channels * sizeof(Float32));
        UInt32 count = frameCount < availableFrames ? frameCount : availableFrames;
        for (UInt32 frame = 0; frame < count; ++frame) {
            UInt64 position = state->frame + frame;
            UInt64 tonePosition = position;
            UInt64 toneLength = state->totalFrames;
            UInt32 activeChannel = 0;
            int toneActive = position < state->totalFrames;
            if (state->channelSweep) {
                const UInt64 toneFrames = 2 * (UInt64)sampleRate;
                const UInt64 stepFrames = 3 * (UInt64)sampleRate;
                UInt64 step = position / stepFrames;
                tonePosition = position % stepFrames;
                toneLength = toneFrames;
                toneActive = step < 4 && tonePosition < toneFrames;
                activeChannel = (UInt32)step;
            }
            double envelope = 0.0;
            if (toneActive) {
                envelope = 1.0;
                if (tonePosition < 2400) envelope = (double)tonePosition / 2400.0;
                if (tonePosition + 2400 > toneLength)
                    envelope = fmin(envelope, (double)(toneLength - tonePosition) / 2400.0);
            }
            Float32 value = (Float32)(state->amplitude * envelope *
                sin(2.0 * M_PI * 440.0 * (double)tonePosition / sampleRate));
            for (UInt32 channel = 0; channel < channels; ++channel) {
                UInt32 absoluteChannel = ioData->mNumberBuffers == 1
                    ? channel : bufferIndex;
                samples[(size_t)frame * channels + channel] =
                    (!state->channelSweep || absoluteChannel == activeChannel) ? value : 0.0f;
            }
        }
    }
    state->frame += frameCount;
    state->callbackCount++;
    return noErr;
}

static AudioDeviceID findDevice(const char *wantedName) {
    AudioObjectPropertyAddress address = {
        kAudioHardwarePropertyDevices,
        kAudioObjectPropertyScopeGlobal,
        kAudioObjectPropertyElementMain
    };
    UInt32 byteSize = 0;
    OSStatus sizeStatus = AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &address, 0, NULL,
                                                         &byteSize);
    if (sizeStatus != noErr || byteSize == 0) {
        fprintf(stderr, "Could not enumerate CoreAudio devices: status=%d size=%u\n",
                (int)sizeStatus, byteSize);
        return kAudioObjectUnknown;
    }
    AudioDeviceID *devices = calloc(1, byteSize);
    if (!devices) return kAudioObjectUnknown;
    UInt32 count = byteSize / sizeof(AudioDeviceID);
    fprintf(stderr, "CoreAudio reports %u devices\n", count);
    AudioDeviceID found = kAudioObjectUnknown;
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, NULL,
                                   &byteSize, devices) != noErr) {
        free(devices);
        return found;
    }
    for (UInt32 i = 0; i < count; ++i) {
        AudioObjectPropertyAddress nameAddress = {
            kAudioObjectPropertyName,
            kAudioObjectPropertyScopeGlobal,
            kAudioObjectPropertyElementMain
        };
        CFStringRef name = NULL;
        UInt32 nameSize = sizeof(name);
        if (AudioObjectGetPropertyData(devices[i], &nameAddress, 0, NULL,
                                       &nameSize, &name) == noErr && name) {
            char utf8[256] = {0};
            if (CFStringGetCString(name, utf8, sizeof(utf8), kCFStringEncodingUTF8) &&
                strcmp(utf8, wantedName) == 0) found = devices[i];
            if (found == kAudioObjectUnknown) fprintf(stderr, "CoreAudio device: %s\n", utf8);
            CFRelease(name);
            if (found != kAudioObjectUnknown) break;
        }
    }
    free(devices);
    return found;
}

int main(int argc, char **argv) {
    UInt32 durationSeconds = 2;
    int silence = 0;
    int channelSweep = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--silence") == 0) {
            silence = 1;
        } else if (strcmp(argv[i], "--channel-sweep") == 0) {
            channelSweep = 1;
        } else if (strcmp(argv[i], "--seconds") == 0 && i + 1 < argc) {
            char *end = NULL;
            unsigned long parsed = strtoul(argv[++i], &end, 10);
            if (!end || *end != '\0' || parsed == 0 || parsed > 120) {
                fprintf(stderr, "Usage: %s [--seconds 1..120] [--silence] [--channel-sweep]\n", argv[0]);
                return 1;
            }
            durationSeconds = (UInt32)parsed;
        } else {
            fprintf(stderr, "Usage: %s [--seconds 1..120] [--silence] [--channel-sweep]\n", argv[0]);
            return 1;
        }
    }

    AudioDeviceID device = findDevice("Akiyama Pulsar");
    if (device == kAudioObjectUnknown) {
        fprintf(stderr, "Akiyama Pulsar is not listed by CoreAudio\n");
        return 2;
    }

    AudioComponentDescription description = {
        kAudioUnitType_Output,
        kAudioUnitSubType_HALOutput,
        kAudioUnitManufacturer_Apple,
        0,
        0
    };
    AudioComponent component = AudioComponentFindNext(NULL, &description);
    AudioUnit unit = NULL;
    if (!component) {
        fprintf(stderr, "HAL output component is unavailable\n");
        return 3;
    }
    OSStatus status = AudioComponentInstanceNew(component, &unit);
    if (status != noErr) {
        fprintf(stderr, "Could not create HAL output unit: %d\n", (int)status);
        return 3;
    }

    status = AudioUnitSetProperty(unit, kAudioOutputUnitProperty_CurrentDevice,
                                  kAudioUnitScope_Global, 0, &device, sizeof(device));
    if (status != noErr) {
        fprintf(stderr, "Could not select Akiyama Pulsar: %d\n", (int)status);
        AudioComponentInstanceDispose(unit);
        return 4;
    }

    AudioStreamBasicDescription format = {0};
    format.mSampleRate = 48000.0;
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagsNativeEndian | kAudioFormatFlagIsPacked;
    format.mBytesPerPacket = 16;
    format.mFramesPerPacket = 1;
    format.mBytesPerFrame = 16;
    format.mChannelsPerFrame = 4;
    format.mBitsPerChannel = 32;
    status = AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat,
                                  kAudioUnitScope_Input, 0, &format, sizeof(format));
    if (status != noErr) {
        fprintf(stderr, "Could not configure 4-channel 48 kHz output: %d\n", (int)status);
        AudioComponentInstanceDispose(unit);
        return 5;
    }

    ToneState tone = {
        .totalFrames = channelSweep ? 12ULL * 48000 : (UInt64)durationSeconds * 48000,
        .amplitude = silence ? 0.0 : 0.01,
        .channelSweep = channelSweep
    };
    AURenderCallbackStruct callback = { renderTone, &tone };
    status = AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback,
                                  kAudioUnitScope_Input, 0, &callback, sizeof(callback));
    if (status == noErr) status = AudioUnitInitialize(unit);
    if (status == noErr) status = AudioOutputUnitStart(unit);
    if (status != noErr) {
        fprintf(stderr, "AudioUnit failed to start Akiyama stream: %d\n", (int)status);
        AudioUnitUninitialize(unit);
        AudioComponentInstanceDispose(unit);
        return 6;
    }

    if (silence) {
        fprintf(stdout, "Akiyama stream started; sending silence for %u seconds on all channels.\n",
                durationSeconds);
    } else if (channelSweep) {
        fprintf(stdout, "Starting a 12-second channel probe at -40 dBFS: output 1, 2, 3, then 4. Each tone lasts 2 seconds, with 1 second of silence between tones.\n");
    } else {
        fprintf(stdout, "Akiyama stream started; outputting a 440 Hz tone at -40 dBFS for %u seconds on all channels.\n",
                durationSeconds);
    }
    fflush(stdout);
    sleep(channelSweep ? 12 : durationSeconds);
    AudioOutputUnitStop(unit);
    AudioUnitUninitialize(unit);
    AudioComponentInstanceDispose(unit);
    fprintf(stdout, "Render callbacks: %llu; frames generated: %llu.\n",
            tone.callbackCount, tone.frame);
    UInt64 minimumFrames = (tone.totalFrames * 95) / 100;
    if (tone.frame < minimumFrames) {
        fprintf(stderr, "Audio stream stopped early: expected at least %llu frames, got %llu.\n",
                (unsigned long long)minimumFrames, (unsigned long long)tone.frame);
        return 8;
    }
    return 0;
}
