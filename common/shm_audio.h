#ifndef NT_SHM_AUDIO_H
#define NT_SHM_AUDIO_H

#include <stdint.h>

/*
 * Lock-Free Bidirectional IVSHMEM Audio Ring ABI (2 MB tail region of 128 MB IVSHMEM BAR)
 *
 * Memory Map inside existing /dev/shm/nt-<vm>-ivshmem (128 MB = 0x08000000):
 *   0x00000000 .. 0x0000FFFF (64 KB)  : NtShmHeader (video + input + IME + whitelist)
 *   0x00010000 .. 0x07810000 (120 MB) : 12 x 10 MB video slots
 *   0x07A00000 .. 0x07C00000 (2 MB)   : NtAudioShm (lock-free playback + capture rings)
 *
 * Zero VM XML changes, zero extra PCI BARs, zero syscall / zero mutex on RT audio threads.
 * Both Windows (WASAPI IAudioClient3) and Linux (JACK / PipeWire / PulseAudio / ALSA)
 * read/write interleaved stereo float32 PCM directly via ACQUIRE/RELEASE atomic counters.
 */

#define NT_AUDIO_SHM_OFFSET     (122u * 1024u * 1024u) /* 0x07A00000 */
#define NT_AUDIO_SHM_MAX_BYTES  (2u * 1024u * 1024u)   /* 2 MB reserved */

#define NT_AUDIO_MAGIC          0x4E544155u /* "NTAU" */
#define NT_AUDIO_VERSION        1u

#define NT_AUDIO_CHANNELS       2u
#define NT_AUDIO_RING_FRAMES    32768u /* Power of 2 (~682 ms @ 48 kHz, 256 KB float32 stereo) */
#define NT_AUDIO_RING_MASK      (NT_AUDIO_RING_FRAMES - 1u)

/* Selectable Microphone Mode (User-controlled for latency vs anti-cheat compatibility) */
#define NT_AUDIO_MIC_AUTO       0u /* Prefer IVSHMEM Virtual Cable if present, else fallback */
#define NT_AUDIO_MIC_SHM_VCABLE 1u /* Ultra-low-latency IVSHMEM -> Windows Virtual Audio Cable */
#define NT_AUDIO_MIC_RDP_AUDIN  2u /* Driverless FreeRDP AUDIN (safe for strict anti-cheat) */
#define NT_AUDIO_MIC_OFF        3u /* Playback only; microphone disabled */

/* Linux active backend IDs (reported in telemetry) */
#define NT_AUDIO_BACKEND_NONE     0u
#define NT_AUDIO_BACKEND_JACK     1u
#define NT_AUDIO_BACKEND_PIPEWIRE 2u
#define NT_AUDIO_BACKEND_PULSE    3u
#define NT_AUDIO_BACKEND_ALSA     4u

typedef struct {
    volatile uint64_t write_pos;       /* Monotonic frames written (producer, RELEASE) */
    volatile uint64_t read_pos;        /* Monotonic frames consumed (consumer, RELEASE) */
    volatile uint32_t sample_rate;     /* Producer native sample rate (e.g. 48000 or 44100) */
    volatile uint32_t channels;        /* Always NT_AUDIO_CHANNELS (2) */
    volatile uint32_t period_frames;   /* Producer engine period in frames */
    volatile uint32_t active;          /* 1 while producer stream is running */
    volatile uint32_t stream_gen;      /* Incremented on format change / device reset */
    volatile uint32_t underruns;       /* Consumer underrun counter */
    volatile uint32_t overruns;        /* Producer overrun (dropped frames) counter */
    volatile uint32_t reserved0;
} NtAudioRingCtrl;

typedef struct {
    volatile uint32_t magic;                  /* NT_AUDIO_MAGIC */
    volatile uint32_t version;                /* NT_AUDIO_VERSION */

    /* Agent (Windows) health & capabilities */
    volatile uint32_t agent_pid;
    volatile uint32_t agent_heartbeat;        /* Incremented periodically by Windows */
    volatile uint32_t win_vcable_found;       /* 1 if Windows found a virtual cable render endpoint */
    volatile uint32_t win_mic_active;         /* 1 if Windows is actively pumping mic -> virtual cable */
    char              win_play_device[128];   /* Friendly name of Windows loopback endpoint */
    char              win_vcable_device[128]; /* Friendly name of Windows virtual cable endpoint */

    /* Host (Linux) health, controls & live telemetry */
    volatile uint32_t host_pid;
    volatile uint32_t host_heartbeat;         /* Incremented periodically by Linux nt-audio-host */
    volatile uint32_t host_backend;           /* NT_AUDIO_BACKEND_* */
    volatile uint32_t host_sample_rate;       /* Linux audio server rate (e.g. 44100) */
    volatile uint32_t host_period_frames;     /* Linux audio period (e.g. 256) */
    volatile uint32_t target_latency_ms;      /* Requested target buffer (ms, 0 = auto minimal) */
    volatile uint32_t requested_mic_mode;     /* NT_AUDIO_MIC_* (written by Linux UI/CLI/host) */
    volatile uint32_t play_fill_frames;       /* Latest observed playback ring fill (producer frames) */
    volatile uint32_t cap_fill_frames;        /* Latest observed capture ring fill (producer frames) */
    volatile uint32_t est_play_latency_us;    /* Live estimated Win->Linux latency in microseconds */
    volatile uint32_t est_cap_latency_us;     /* Live estimated Linux->Win mic latency in microseconds */
    volatile uint32_t pad0;

    /* Ring controllers (cache-line separated) */
    NtAudioRingCtrl   play;                   /* Producer: Windows WASAPI | Consumer: Linux */
    uint8_t           _pad1[64 - (sizeof(NtAudioRingCtrl) % 64)];
    NtAudioRingCtrl   cap;                    /* Producer: Linux          | Consumer: Windows */
    uint8_t           _pad2[64 - (sizeof(NtAudioRingCtrl) % 64)];

    /* Interleaved stereo float32 PCM sample buffers (256 KB each) */
    float             play_buf[NT_AUDIO_RING_FRAMES * NT_AUDIO_CHANNELS];
    float             cap_buf[NT_AUDIO_RING_FRAMES * NT_AUDIO_CHANNELS];
} NtAudioShm;

/* Compile-time guard: must fit strictly inside the 2 MB tail slot */
typedef char nt_audio_shm_size_check[
    (sizeof(NtAudioShm) <= NT_AUDIO_SHM_MAX_BYTES) ? 1 : -1
];

static inline const char *nt_audio_backend_name(uint32_t id) {
    switch (id) {
        case NT_AUDIO_BACKEND_JACK:     return "jack";
        case NT_AUDIO_BACKEND_PIPEWIRE: return "pipewire";
        case NT_AUDIO_BACKEND_PULSE:    return "pulse";
        case NT_AUDIO_BACKEND_ALSA:     return "alsa";
        default:                        return "none";
    }
}

static inline const char *nt_audio_mic_mode_name(uint32_t mode) {
    switch (mode) {
        case NT_AUDIO_MIC_AUTO:       return "auto";
        case NT_AUDIO_MIC_SHM_VCABLE: return "shm-vcable";
        case NT_AUDIO_MIC_RDP_AUDIN:  return "rdp-audin";
        case NT_AUDIO_MIC_OFF:        return "off";
        default:                      return "auto";
    }
}

#endif /* NT_SHM_AUDIO_H */
