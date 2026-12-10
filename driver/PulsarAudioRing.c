#include "PulsarAudioRing.h"

#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

enum {
    kPulsarChannels = 4,
    kRingCapacityFrames = 8192,
    kPlaybackTargetQueueFrames = 1536
};

static const double kPlaybackMaxRateCorrection = 0.01;
static const double kPlaybackRateSmoothing = 0.10;

struct PulsarAudioRing {
    _Atomic uint32_t playbackRead;
    _Atomic uint32_t playbackWrite;
    _Atomic uint64_t playbackHalDroppedFrames;
    _Atomic uint64_t playbackUSBUnderrunFrames;
    double playbackPhase;
    double playbackSourceFramesPerOutputFrame;
    _Atomic uint32_t captureRead;
    _Atomic uint32_t captureWrite;
    float playback[kRingCapacityFrames * kPulsarChannels];
    float capture[kRingCapacityFrames * kPulsarChannels];
};

static uint32_t available(uint32_t readIndex, uint32_t writeIndex) {
    return writeIndex - readIndex;
}

PulsarAudioRing *PulsarAudioRingCreate(void) {
    PulsarAudioRing *ring = calloc(1, sizeof(PulsarAudioRing));
    if (!ring) return NULL;
    atomic_init(&ring->playbackRead, 0);
    atomic_init(&ring->playbackWrite, 0);
    atomic_init(&ring->playbackHalDroppedFrames, 0);
    atomic_init(&ring->playbackUSBUnderrunFrames, 0);
    ring->playbackPhase = 0.0;
    ring->playbackSourceFramesPerOutputFrame = 1.0;
    atomic_init(&ring->captureRead, 0);
    atomic_init(&ring->captureWrite, 0);
    return ring;
}

void PulsarAudioRingDestroy(PulsarAudioRing *ring) {
    free(ring);
}

size_t PulsarAudioRingWritePlaybackFloat(PulsarAudioRing *ring,
                                         const float *samples,
                                         size_t frameCount) {
    if (!ring || !samples) return 0;
    uint32_t writeIndex = atomic_load_explicit(&ring->playbackWrite, memory_order_relaxed);
    uint32_t readIndex = atomic_load_explicit(&ring->playbackRead, memory_order_acquire);
    uint32_t freeFrames = kRingCapacityFrames - available(readIndex, writeIndex);
    if (frameCount > freeFrames) {
        atomic_fetch_add_explicit(&ring->playbackHalDroppedFrames,
                                  frameCount - freeFrames, memory_order_relaxed);
        frameCount = freeFrames;
    }
    for (size_t frame = 0; frame < frameCount; frame++) {
        size_t slot = (writeIndex + (uint32_t)frame) & (kRingCapacityFrames - 1);
        memcpy(&ring->playback[slot * kPulsarChannels],
               &samples[frame * kPulsarChannels], kPulsarChannels * sizeof(float));
    }
    atomic_store_explicit(&ring->playbackWrite, writeIndex + (uint32_t)frameCount,
                          memory_order_release);
    return frameCount;
}

size_t PulsarAudioRingReadPlaybackInt16(PulsarAudioRing *ring,
                                        int16_t *samples,
                                        size_t frameCount) {
    if (!samples) return 0;
    if (!ring) {
        memset(samples, 0, frameCount * kPulsarChannels * sizeof(int16_t));
        return 0;
    }
    uint32_t readIndex = atomic_load_explicit(&ring->playbackRead, memory_order_relaxed);
    uint32_t writeIndex = atomic_load_explicit(&ring->playbackWrite, memory_order_acquire);
    uint32_t ready = available(readIndex, writeIndex);
    size_t readFrames = frameCount < ready ? frameCount : ready;
    for (size_t frame = 0; frame < readFrames; frame++) {
        size_t slot = (readIndex + (uint32_t)frame) & (kRingCapacityFrames - 1);
        for (size_t channel = 0; channel < kPulsarChannels; channel++) {
            float value = ring->playback[slot * kPulsarChannels + channel];
            if (!isfinite(value)) value = 0.0f;
            if (value >= 1.0f) samples[frame * kPulsarChannels + channel] = INT16_MAX;
            else if (value <= -1.0f) samples[frame * kPulsarChannels + channel] = INT16_MIN;
            else samples[frame * kPulsarChannels + channel] = (int16_t)lrintf(value * 32768.0f);
        }
    }
    if (readFrames < frameCount) {
        atomic_fetch_add_explicit(&ring->playbackUSBUnderrunFrames,
                                  frameCount - readFrames, memory_order_relaxed);
        memset(&samples[readFrames * kPulsarChannels], 0,
               (frameCount - readFrames) * kPulsarChannels * sizeof(int16_t));
    }
    atomic_store_explicit(&ring->playbackRead, readIndex + (uint32_t)readFrames,
                          memory_order_release);
    return readFrames;
}

size_t PulsarAudioRingReadPlaybackInt16Adaptive(PulsarAudioRing *ring,
                                                int16_t *samples,
                                                size_t frameCount) {
    if (!samples) return 0;
    if (!ring) {
        memset(samples, 0, frameCount * kPulsarChannels * sizeof(int16_t));
        return 0;
    }

    uint32_t readIndex = atomic_load_explicit(&ring->playbackRead, memory_order_relaxed);
    uint32_t writeIndex = atomic_load_explicit(&ring->playbackWrite, memory_order_acquire);
    uint32_t ready = available(readIndex, writeIndex);

    double desiredCorrection = 0.0;
    if (ready > kPlaybackTargetQueueFrames) {
        desiredCorrection = (double)(ready - kPlaybackTargetQueueFrames) * 0.000001;
        if (desiredCorrection > kPlaybackMaxRateCorrection)
            desiredCorrection = kPlaybackMaxRateCorrection;
    }
    double desiredRate = 1.0 + desiredCorrection;
    ring->playbackSourceFramesPerOutputFrame +=
        (desiredRate - ring->playbackSourceFramesPerOutputFrame) * kPlaybackRateSmoothing;

    double phase = ring->playbackPhase;
    double rate = ring->playbackSourceFramesPerOutputFrame;
    size_t renderedFrames = 0;
    for (size_t frame = 0; frame < frameCount; frame++) {
        double sourcePosition = phase + (double)frame * rate;
        uint32_t sourceFrame = (uint32_t)sourcePosition;
        if (sourceFrame >= ready) {
            memset(&samples[frame * kPulsarChannels], 0,
                   kPulsarChannels * sizeof(int16_t));
            continue;
        }

        double fraction = sourcePosition - sourceFrame;
        uint32_t nextFrame = sourceFrame + 1 < ready ? sourceFrame + 1 : sourceFrame;
        size_t sourceSlot = (readIndex + sourceFrame) & (kRingCapacityFrames - 1);
        size_t nextSlot = (readIndex + nextFrame) & (kRingCapacityFrames - 1);
        for (size_t channel = 0; channel < kPulsarChannels; channel++) {
            float first = ring->playback[sourceSlot * kPulsarChannels + channel];
            float second = ring->playback[nextSlot * kPulsarChannels + channel];
            double value = (double)first + ((double)second - first) * fraction;
            if (!isfinite(value)) value = 0.0;
            if (value >= 1.0) samples[frame * kPulsarChannels + channel] = INT16_MAX;
            else if (value <= -1.0) samples[frame * kPulsarChannels + channel] = INT16_MIN;
            else samples[frame * kPulsarChannels + channel] = (int16_t)lrint(value * 32768.0);
        }
        renderedFrames++;
    }

    double endPhase = phase + (double)frameCount * rate;
    uint32_t consumedFrames = (uint32_t)endPhase;
    if (consumedFrames > ready) {
        consumedFrames = ready;
        ring->playbackPhase = 0.0;
    } else {
        ring->playbackPhase = endPhase - consumedFrames;
    }
    if (renderedFrames < frameCount) {
        atomic_fetch_add_explicit(&ring->playbackUSBUnderrunFrames,
                                  frameCount - renderedFrames, memory_order_relaxed);
    }
    atomic_store_explicit(&ring->playbackRead, readIndex + consumedFrames,
                          memory_order_release);
    return renderedFrames;
}

void PulsarAudioRingGetPlaybackStats(const PulsarAudioRing *ring,
                                    PulsarAudioRingPlaybackStats *stats) {
    if (!stats) return;
    if (!ring) {
        memset(stats, 0, sizeof(*stats));
        return;
    }
    uint32_t readIndex = atomic_load_explicit(&ring->playbackRead, memory_order_acquire);
    uint32_t writeIndex = atomic_load_explicit(&ring->playbackWrite, memory_order_acquire);
    stats->queuedFrames = available(readIndex, writeIndex);
    stats->halDroppedFrames = atomic_load_explicit(&ring->playbackHalDroppedFrames,
                                                   memory_order_relaxed);
    stats->usbUnderrunFrames = atomic_load_explicit(&ring->playbackUSBUnderrunFrames,
                                                    memory_order_relaxed);
    stats->playbackSourceFramesPerOutputFrame = ring->playbackSourceFramesPerOutputFrame;
}

size_t PulsarAudioRingWriteCaptureInt16(PulsarAudioRing *ring,
                                        const int16_t *samples,
                                        size_t frameCount) {
    if (!ring || !samples) return 0;
    uint32_t writeIndex = atomic_load_explicit(&ring->captureWrite, memory_order_relaxed);
    uint32_t readIndex = atomic_load_explicit(&ring->captureRead, memory_order_acquire);
    uint32_t freeFrames = kRingCapacityFrames - available(readIndex, writeIndex);
    if (frameCount > freeFrames) frameCount = freeFrames;
    for (size_t frame = 0; frame < frameCount; frame++) {
        size_t slot = (writeIndex + (uint32_t)frame) & (kRingCapacityFrames - 1);
        for (size_t channel = 0; channel < kPulsarChannels; channel++) {
            ring->capture[slot * kPulsarChannels + channel] =
                (float)samples[frame * kPulsarChannels + channel] / 32768.0f;
        }
    }
    atomic_store_explicit(&ring->captureWrite, writeIndex + (uint32_t)frameCount,
                          memory_order_release);
    return frameCount;
}

size_t PulsarAudioRingReadCaptureFloat(PulsarAudioRing *ring,
                                       float *samples,
                                       size_t frameCount) {
    if (!samples) return 0;
    if (!ring) {
        memset(samples, 0, frameCount * kPulsarChannels * sizeof(float));
        return 0;
    }
    uint32_t readIndex = atomic_load_explicit(&ring->captureRead, memory_order_relaxed);
    uint32_t writeIndex = atomic_load_explicit(&ring->captureWrite, memory_order_acquire);
    uint32_t ready = available(readIndex, writeIndex);
    size_t readFrames = frameCount < ready ? frameCount : ready;
    for (size_t frame = 0; frame < readFrames; frame++) {
        size_t slot = (readIndex + (uint32_t)frame) & (kRingCapacityFrames - 1);
        memcpy(&samples[frame * kPulsarChannels],
               &ring->capture[slot * kPulsarChannels], kPulsarChannels * sizeof(float));
    }
    if (readFrames < frameCount) {
        memset(&samples[readFrames * kPulsarChannels], 0,
               (frameCount - readFrames) * kPulsarChannels * sizeof(float));
    }
    atomic_store_explicit(&ring->captureRead, readIndex + (uint32_t)readFrames,
                          memory_order_release);
    return readFrames;
}
