#include "../PulsarAudioRing.h"

#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { kChannels = 4, kRingCapacityFrames = 8192 };

static void testPlaybackConversionAndUnderflow(PulsarAudioRing *ring) {
    int16_t output[2 * kChannels];
    memset(output, 0x7f, sizeof(output));
    assert(PulsarAudioRingReadPlaybackInt16(ring, output, 2) == 0);
    for (size_t i = 0; i < 2 * kChannels; i++) assert(output[i] == 0);

    const float input[2 * kChannels] = {
        -1.0f, -0.5f, 0.5f, 1.0f,
        -0.25f, 0.0f, 0.25f, 2.0f
    };
    assert(PulsarAudioRingWritePlaybackFloat(ring, input, 2) == 2);
    assert(PulsarAudioRingReadPlaybackInt16(ring, output, 2) == 2);
    const int16_t expected[2 * kChannels] = {
        INT16_MIN, -16384, 16384, INT16_MAX,
        -8192, 0, 8192, INT16_MAX
    };
    assert(memcmp(output, expected, sizeof(expected)) == 0);
}

static void testCaptureConversion(PulsarAudioRing *ring) {
    const int16_t input[2 * kChannels] = {
        INT16_MIN, -16384, 0, INT16_MAX,
        3276, -3276, 8192, -8192
    };
    float output[2 * kChannels];
    assert(PulsarAudioRingWriteCaptureInt16(ring, input, 2) == 2);
    assert(PulsarAudioRingReadCaptureFloat(ring, output, 2) == 2);
    for (size_t i = 0; i < 2 * kChannels; i++) {
        float expected = (float)input[i] / 32768.0f;
        assert(fabsf(output[i] - expected) < 1e-7f);
    }
}

static void testAdaptivePlaybackDrift(PulsarAudioRing *ring) {
    float *input = calloc(kRingCapacityFrames * kChannels, sizeof(float));
    int16_t output[384 * kChannels];
    assert(input);
    for (size_t i = 0; i < kRingCapacityFrames * kChannels; i++) input[i] = 0.25f;
    assert(PulsarAudioRingWritePlaybackFloat(ring, input, kRingCapacityFrames) ==
           kRingCapacityFrames);
    for (size_t transfer = 0; transfer < 20; transfer++) {
        assert(PulsarAudioRingReadPlaybackInt16Adaptive(ring, output, 384) == 384);
        for (size_t i = 0; i < 384 * kChannels; i++) assert(output[i] == 8192);
    }
    PulsarAudioRingPlaybackStats stats = {0};
    PulsarAudioRingGetPlaybackStats(ring, &stats);
    assert(stats.halDroppedFrames == 0);
    assert(stats.usbUnderrunFrames == 0);
    assert(stats.queuedFrames < kRingCapacityFrames);
    assert(stats.queuedFrames < 8192 - (20 * 384));
    assert(stats.playbackSourceFramesPerOutputFrame > 1.0);
    free(input);
}

static void testPlaybackCapacityAndWraparound(PulsarAudioRing *ring) {
    float *input = calloc(kRingCapacityFrames * kChannels, sizeof(float));
    int16_t *output = calloc(kRingCapacityFrames * kChannels, sizeof(int16_t));
    assert(input && output);

    for (uint32_t frame = 0; frame < kRingCapacityFrames; frame++) {
        float value = (float)(frame % 100) / 100.0f;
        for (size_t channel = 0; channel < kChannels; channel++)
            input[frame * kChannels + channel] = value;
    }
    assert(PulsarAudioRingWritePlaybackFloat(ring, input, kRingCapacityFrames) ==
           kRingCapacityFrames);
    assert(PulsarAudioRingWritePlaybackFloat(ring, input, 1) == 0);

    const size_t firstRead = kRingCapacityFrames - 4;
    assert(PulsarAudioRingReadPlaybackInt16(ring, output, firstRead) == firstRead);
    assert(PulsarAudioRingWritePlaybackFloat(ring, input, 5) == 5);

    int16_t tail[9 * kChannels];
    assert(PulsarAudioRingReadPlaybackInt16(ring, tail, 9) == 9);
    for (size_t frame = 0; frame < 4; frame++) {
        int16_t expected = (int16_t)lrintf(input[(firstRead + frame) * kChannels] * 32768.0f);
        for (size_t channel = 0; channel < kChannels; channel++)
            assert(tail[frame * kChannels + channel] == expected);
    }
    for (size_t frame = 4; frame < 9; frame++) {
        int16_t expected = (int16_t)lrintf(input[(frame - 4) * kChannels] * 32768.0f);
        for (size_t channel = 0; channel < kChannels; channel++)
            assert(tail[frame * kChannels + channel] == expected);
    }
    free(input);
    free(output);
}

int main(void) {
    PulsarAudioRing *ring = PulsarAudioRingCreate();
    assert(ring);
    testPlaybackConversionAndUnderflow(ring);
    testCaptureConversion(ring);
    testPlaybackCapacityAndWraparound(ring);
    PulsarAudioRingPlaybackStats stats = {0};
    PulsarAudioRingGetPlaybackStats(ring, &stats);
    assert(stats.halDroppedFrames == 1);
    assert(stats.usbUnderrunFrames == 2);
    assert(stats.queuedFrames == 0);
    PulsarAudioRingDestroy(ring);
    ring = PulsarAudioRingCreate();
    assert(ring);
    testAdaptivePlaybackDrift(ring);
    PulsarAudioRingDestroy(ring);
    puts("PulsarAudioRing: conversion, underflow, capacity, wraparound, and diagnostics checks passed.");
    return 0;
}
