#include "audio_dsp.h"
#include <string.h>

void nt_ring_reset(NtAudioRingCtrl *ctrl) {
    uint64_t w = __atomic_load_n(&ctrl->write_pos, __ATOMIC_ACQUIRE);
    __atomic_store_n(&ctrl->read_pos, w, __ATOMIC_RELEASE);
}

uint32_t nt_ring_avail_read(const NtAudioRingCtrl *ctrl) {
    uint64_t w = __atomic_load_n(&ctrl->write_pos, __ATOMIC_ACQUIRE);
    uint64_t r = __atomic_load_n(&ctrl->read_pos, __ATOMIC_ACQUIRE);
    if (w <= r) return 0;
    uint64_t diff = w - r;
    if (diff > NT_AUDIO_RING_FRAMES) return NT_AUDIO_RING_FRAMES;
    return (uint32_t)diff;
}

uint32_t nt_ring_avail_write(const NtAudioRingCtrl *ctrl) {
    uint32_t used = nt_ring_avail_read(ctrl);
    return (used >= NT_AUDIO_RING_FRAMES) ? 0u : (NT_AUDIO_RING_FRAMES - used);
}

uint32_t nt_ring_write(NtAudioRingCtrl *ctrl, float *buf, const float *src, uint32_t nframes) {
    if (!ctrl || !buf || !src || nframes == 0) return 0;
    uint64_t w = __atomic_load_n(&ctrl->write_pos, __ATOMIC_RELAXED);
    uint64_t r = __atomic_load_n(&ctrl->read_pos, __ATOMIC_ACQUIRE);
    uint64_t used = (w >= r) ? (w - r) : 0;
    if (used >= NT_AUDIO_RING_FRAMES) {
        __atomic_add_fetch(&ctrl->overruns, 1u, __ATOMIC_RELAXED);
        return 0;
    }
    uint32_t free_f = (uint32_t)(NT_AUDIO_RING_FRAMES - used);
    uint32_t to_write = (nframes <= free_f) ? nframes : free_f;
    if (to_write < nframes) {
        __atomic_add_fetch(&ctrl->overruns, 1u, __ATOMIC_RELAXED);
    }

    uint32_t idx = (uint32_t)(w & NT_AUDIO_RING_MASK);
    uint32_t first = NT_AUDIO_RING_FRAMES - idx;
    if (first > to_write) first = to_write;
    memcpy(&buf[idx * 2u], src, (size_t)first * 2u * sizeof(float));
    if (to_write > first) {
        memcpy(&buf[0], &src[first * 2u], (size_t)(to_write - first) * 2u * sizeof(float));
    }
    __atomic_store_n(&ctrl->write_pos, w + to_write, __ATOMIC_RELEASE);
    return to_write;
}

uint32_t nt_ring_read(NtAudioRingCtrl *ctrl, const float *buf, float *dst, uint32_t nframes) {
    if (!ctrl || !buf || !dst || nframes == 0) return 0;
    uint64_t r = __atomic_load_n(&ctrl->read_pos, __ATOMIC_RELAXED);
    uint64_t w = __atomic_load_n(&ctrl->write_pos, __ATOMIC_ACQUIRE);
    if (w <= r) return 0;
    uint64_t avail = w - r;
    if (avail > NT_AUDIO_RING_FRAMES) {
        /* Consumer fell way behind — jump forward to newest data */
        r = w - NT_AUDIO_RING_FRAMES;
        avail = NT_AUDIO_RING_FRAMES;
    }
    uint32_t to_read = (nframes <= avail) ? nframes : (uint32_t)avail;

    uint32_t idx = (uint32_t)(r & NT_AUDIO_RING_MASK);
    uint32_t first = NT_AUDIO_RING_FRAMES - idx;
    if (first > to_read) first = to_read;
    memcpy(dst, &buf[idx * 2u], (size_t)first * 2u * sizeof(float));
    if (to_read > first) {
        memcpy(&dst[first * 2u], &buf[0], (size_t)(to_read - first) * 2u * sizeof(float));
    }
    __atomic_store_n(&ctrl->read_pos, r + to_read, __ATOMIC_RELEASE);
    return to_read;
}

void nt_resampler_init(NtAudioResampler *rs) {
    memset(rs, 0, sizeof(*rs));
    rs->last_ratio = 1.0;
}

static inline void write_out_sample(uint32_t i, float l, float r,
                                    float *interleaved, float *out_l, float *out_r) {
    if (interleaved) {
        interleaved[i * 2u]     = l;
        interleaved[i * 2u + 1] = r;
    }
    if (out_l) out_l[i] = l;
    if (out_r) out_r[i] = r;
}

static inline void zero_output(uint32_t start, uint32_t count,
                               float *interleaved, float *out_l, float *out_r) {
    if (start >= count) return;
    uint32_t n = count - start;
    if (interleaved) memset(&interleaved[start * 2u], 0, (size_t)n * 2u * sizeof(float));
    if (out_l) memset(&out_l[start], 0, (size_t)n * sizeof(float));
    if (out_r) memset(&out_r[start], 0, (size_t)n * sizeof(float));
}

static inline int pop_one_frame(NtAudioRingCtrl *ctrl, const float *ring_buf,
                                uint64_t *r_local, uint64_t w_snap, float *l, float *r) {
    if (*r_local >= w_snap) return 0;
    uint32_t idx = (uint32_t)((*r_local) & NT_AUDIO_RING_MASK);
    *l = ring_buf[idx * 2u];
    *r = ring_buf[idx * 2u + 1u];
    (*r_local)++;
    (void)ctrl;
    return 1;
}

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
) {
    if (!rs || !ctrl || !ring_buf || out_frames == 0) return;
    if (in_rate < 8000 || in_rate > 384000 || out_rate < 8000 || out_rate > 384000) {
        zero_output(0, out_frames, out_interleaved, out_l, out_r);
        return;
    }

    uint32_t gen = __atomic_load_n(&ctrl->stream_gen, __ATOMIC_ACQUIRE);
    if (gen != rs->last_gen) {
        nt_resampler_init(rs);
        rs->last_gen = gen;
    }

    uint64_t w = __atomic_load_n(&ctrl->write_pos, __ATOMIC_ACQUIRE);
    uint64_t r = __atomic_load_n(&ctrl->read_pos, __ATOMIC_RELAXED);
    if (w < r) {
        r = w;
        __atomic_store_n(&ctrl->read_pos, r, __ATOMIC_RELEASE);
    }
    uint64_t avail = w - r;

    uint32_t consume_in = (uint32_t)((double)out_frames * ((double)in_rate / (double)out_rate)) + 4u;
    uint32_t prod_per = __atomic_load_n(&ctrl->period_frames, __ATOMIC_ACQUIRE);
    uint32_t math_min = consume_in + (prod_per > 0 ? prod_per : 64u);
    if (target_fill_frames < math_min) target_fill_frames = math_min;
    if (target_fill_frames > NT_AUDIO_RING_FRAMES / 2u) target_fill_frames = NT_AUDIO_RING_FRAMES / 2u;

    /* Emergency latency cap: if producer burst way ahead (e.g. VM pause/resume), trim cleanly */
    uint64_t max_allowed = (uint64_t)target_fill_frames * 4u + 1024u;
    if (max_allowed > NT_AUDIO_RING_FRAMES - 64u) max_allowed = NT_AUDIO_RING_FRAMES - 64u;
    if (avail > max_allowed) {
        r = w - target_fill_frames;
        avail = target_fill_frames;
        rs->has_samples = 0;
        rs->frac = 0.0;
        rs->err_integral = 0.0;
        rs->smooth_fill = (double)target_fill_frames;
    }

    if (!rs->primed) {
        if (avail < target_fill_frames) {
            zero_output(0, out_frames, out_interleaved, out_l, out_r);
            return;
        }
        rs->primed = 1;
        rs->smooth_fill = (double)avail;
        rs->err_integral = 0.0;
    }

    /* Smooth fill tracking + gentle PI clock-drift compensation (max +/-0.4% pitch shift: inaudible!) */
    rs->smooth_fill = 0.92 * rs->smooth_fill + 0.08 * (double)avail;
    double err = (rs->smooth_fill - (double)target_fill_frames) / (double)target_fill_frames;
    rs->err_integral += err * 0.0005;
    if (rs->err_integral > 0.004)  rs->err_integral = 0.004;
    if (rs->err_integral < -0.004) rs->err_integral = -0.004;

    double adj = err * 0.002 + rs->err_integral;
    if (adj > 0.004)  adj = 0.004;
    if (adj < -0.004) adj = -0.004;

    double base_ratio = (double)in_rate / (double)out_rate;
    double step = base_ratio * (1.0 + adj);
    rs->last_ratio = step;

    if (!rs->has_samples) {
        if (!pop_one_frame(ctrl, ring_buf, &r, w, &rs->prev_l, &rs->prev_r) ||
            !pop_one_frame(ctrl, ring_buf, &r, w, &rs->cur_l, &rs->cur_r)) {
            __atomic_store_n(&ctrl->read_pos, r, __ATOMIC_RELEASE);
            rs->primed = 0;
            zero_output(0, out_frames, out_interleaved, out_l, out_r);
            return;
        }
        rs->has_samples = 1;
        rs->frac = 0.0;
    }

    uint32_t produced = 0;
    for (uint32_t i = 0; i < out_frames; i++) {
        float t = (float)rs->frac;
        float sl = rs->prev_l + (rs->cur_l - rs->prev_l) * t;
        float sr = rs->prev_r + (rs->cur_r - rs->prev_r) * t;
        write_out_sample(i, sl, sr, out_interleaved, out_l, out_r);
        produced++;

        rs->frac += step;
        while (rs->frac >= 1.0) {
            rs->prev_l = rs->cur_l;
            rs->prev_r = rs->cur_r;
            if (!pop_one_frame(ctrl, ring_buf, &r, w, &rs->cur_l, &rs->cur_r)) {
                /* Underrun: soft fade-out tail to prevent audible click, re-prime cleanly */
                __atomic_add_fetch(&ctrl->underruns, 1u, __ATOMIC_RELAXED);
                rs->primed = 0;
                rs->has_samples = 0;
                rs->frac = 0.0;
                uint32_t fade_n = out_frames - produced;
                if (fade_n > 32u) fade_n = 32u;
                for (uint32_t k = 0; k < fade_n; k++) {
                    float g = 1.0f - ((float)(k + 1u) / (float)(fade_n + 1u));
                    write_out_sample(produced + k, rs->prev_l * g, rs->prev_r * g,
                                     out_interleaved, out_l, out_r);
                }
                zero_output(produced + fade_n, out_frames, out_interleaved, out_l, out_r);
                __atomic_store_n(&ctrl->read_pos, r, __ATOMIC_RELEASE);
                return;
            }
            rs->frac -= 1.0;
        }
    }

    __atomic_store_n(&ctrl->read_pos, r, __ATOMIC_RELEASE);
}
