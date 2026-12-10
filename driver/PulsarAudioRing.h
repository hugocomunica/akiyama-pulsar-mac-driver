#ifndef PULSAR_AUDIO_RING_H
#define PULSAR_AUDIO_RING_H

#include <stddef.h>
#include <stdint.h>

typedef struct PulsarAudioRing PulsarAudioRing;

typedef struct {
    uint64_t halDroppedFrames;
    uint64_t usbUnderrunFrames;
    uint32_t queuedFrames;
    double playbackSourceFramesPerOutputFrame;
} PulsarAudioRingPlaybackStats;

/// Allocate/free outside real-time audio and USB completion callbacks.
PulsarAudioRing *PulsarAudioRingCreate(void);
void PulsarAudioRingDestroy(PulsarAudioRing *ring);

/// HAL output producer: interleaved four-channel float32 frames -> USB queue.
size_t PulsarAudioRingWritePlaybackFloat(PulsarAudioRing *ring,
                                         const float *interleaved,
                                         size_t frameCount);

/// USB playback consumer: converts queued frames to interleaved signed 16-bit PCM.
/// Fills any underrun portion with silence; returns the number of real frames read.
size_t PulsarAudioRingReadPlaybackInt16(PulsarAudioRing *ring,
                                        int16_t *interleaved,
                                        size_t frameCount);

/// Playback reader for USB packets that gently corrects producer/consumer clock drift.
size_t PulsarAudioRingReadPlaybackInt16Adaptive(PulsarAudioRing *ring,
                                                int16_t *interleaved,
                                                size_t frameCount);

/// Read playback health counters without blocking either audio thread.
void PulsarAudioRingGetPlaybackStats(const PulsarAudioRing *ring,
                                    PulsarAudioRingPlaybackStats *stats);

/// USB capture producer: signed 16-bit PCM -> float32 HAL input queue.
size_t PulsarAudioRingWriteCaptureInt16(PulsarAudioRing *ring,
                                        const int16_t *interleaved,
                                        size_t frameCount);

/// HAL input consumer: copies queued frames and fills any overrun portion with silence.
size_t PulsarAudioRingReadCaptureFloat(PulsarAudioRing *ring,
                                       float *interleaved,
                                       size_t frameCount);

#endif
