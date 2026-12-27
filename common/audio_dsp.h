#ifndef NT_AUDIO_DSP_H
#define NT_AUDIO_DSP_H

#include <stdint.h>
#include <stddef.h>
#include "shm_audio.h"

/*
 * Real-time safe, allocation-free SPSC ring I/O + fractional linear resampler
 * with adaptive PI clock-drift compensation (bridges independent Windows & Linux
 * audio clocks with sub-millisecond jitter and zero buffer bloat).
 */

typedef struct {
    double   frac;           /* Sub-sample interpolation phase [0.0, 1.0) */
    float    prev_l;         /* Last consumed left sample (for interpolation) */
    float    prev_r;         /* Last consumed right sample */
    float    cur_l;          /* Current left sample */
    float    cur_r;          /* Current right sample */
    int      primed;         /* 1 once ring has reached initial target fill */
    int      has_samples;    /* 1 once prev/cur are initialized */
    uint32_t last_gen;       /* Detects producer format/stream resets */
    double   err_integral;   /* PI controller integral term */
    double   smooth_fill;    /* Low-pass filtered ring fill (frames) */
    double   last_ratio;     /* Telemetry: current resampling step ratio */
} NtAudioResampler;

void     nt_ring_reset(NtAudioRingCtrl *ctrl);
uint32_t nt_ring_avail_read(const NtAudioRingCtrl *ctrl);
uint32_t nt_ring_avail_write(const NtAudioRingCtrl *ctrl);

/* Producer: push `nframes` interleaved stereo float32 frames into lock-free ring.
 * If ring is full, drops oldest space or truncates without blocking. Returns frames written. */
uint32_t nt_ring_write(NtAudioRingCtrl *ctrl, float *buf, const float *src, uint32_t nframes);

/* Consumer: pop up to `nframes` interleaved stereo float32 frames. Returns frames read. */
uint32_t nt_ring_read(NtAudioRingCtrl *ctrl, const float *buf, float *dst, uint32_t nframes);

void     nt_resampler_init(NtAudioResampler *rs);

/*
 * Pull `out_frames` stereo float32 frames from `ctrl`/`buf` (at `in_rate`) into
 * interleaved `out_interleaved` OR deinterleaved `out_l`/`out_r` (at `out_rate`).
 * Dynamically compensates clock drift to hold ring fill near `target_fill_frames`.
 * Zero malloc, zero syscalls — 100% safe inside JACK / PipeWire real-time callbacks!
 */
void nt_resampler_pull(
    NtAudioResampler *rs,
    NtAudioRingCtrl *ctrl,
    const float *ring_buf,
    uint32_t in_rate,
    uint32_t out_rate,
    uint32_t target_fill_frames,
    uint32_t out_frames,
    float *out_interleaved,
    float *out_l,
    float *out_r
);

#endif /* NT_AUDIO_DSP_H */
