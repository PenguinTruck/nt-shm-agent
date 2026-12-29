#define _WIN32_WINNT 0x0A00
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <ksmedia.h>
#include <avrt.h>
#include <functiondiscoverykeys_devpkey.h>
#include <propvarutil.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>

#include "shm_audio.h"
#include "audio_dsp.h"
#include "nt_audio_win.h"

/* Local GUID definitions so linking never depends on fragile MinGW libuuid variants */
static const CLSID CLSID_MMDeviceEnumerator_L =
    {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
static const IID IID_IMMDeviceEnumerator_L =
    {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
static const IID IID_IAudioClient_L =
    {0x1CB9AD4C, 0xDBFA, 0x4C32, {0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2}};
static const IID IID_IAudioClient3_L =
    {0x7ED4EE07, 0x8E67, 0x4CD4, {0x8C, 0x1A, 0x2B, 0x7A, 0x59, 0x87, 0xAD, 0x42}};
static const IID IID_IAudioCaptureClient_L =
    {0xC8ADBD64, 0xE71E, 0x48A0, {0xA4, 0xDE, 0x18, 0x5C, 0x39, 0x5C, 0xD3, 0x17}};
static const IID IID_IAudioRenderClient_L =
    {0xF294ACFC, 0x3146, 0x4483, {0xA7, 0xBF, 0xAD, 0xDC, 0xA7, 0xC2, 0x60, 0xE2}};
static const GUID KSDATAFORMAT_SUBTYPE_IEEE_FLOAT_L =
    {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};
static const GUID KSDATAFORMAT_SUBTYPE_PCM_L =
    {0x00000001, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};
static const PROPERTYKEY PKEY_FriendlyName_L = {
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14
};

static NtAudioShm  *g_ashm = NULL;
static volatile LONG g_audio_stop = 0;
static HANDLE g_play_th = NULL;
static HANDLE g_cap_th  = NULL;

/* Return 1 only while Linux v1 nt-audio-host is actually attached to IVSHMEM.
 * When nt-hda v2 (PCIe Intel HDA) is used, host_pid is 0; keeping v1's silent
 * IAudioClient3(minP=128) anchor closed prevents forcing cbl=2048 and prevents
 * nt-shm-agent restarts from tearing down Windows's HDA stream out from under apps! */
static int v1_audio_host_active(void) {
    if (!g_ashm) return 0;
    return __atomic_load_n(&g_ashm->host_pid, __ATOMIC_ACQUIRE) != 0u;
}

static void read_device_friendly_name(IMMDevice *dev, char *out, size_t cap) {
    out[0] = '\0';
    IPropertyStore *ps = NULL;
    if (FAILED(IMMDevice_OpenPropertyStore(dev, STGM_READ, &ps)) || !ps) return;
    PROPVARIANT var;
    PropVariantInit(&var);
    if (SUCCEEDED(IPropertyStore_GetValue(ps, &PKEY_FriendlyName_L, &var))) {
        if (var.vt == VT_LPWSTR && var.pwszVal) {
            WideCharToMultiByte(CP_UTF8, 0, var.pwszVal, -1, out, (int)cap, NULL, NULL);
            out[cap - 1] = '\0';
        }
        PropVariantClear(&var);
    }
    IPropertyStore_Release(ps);
}

static int fmt_is_float32(const WAVEFORMATEX *wf) {
    if (wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT && wf->wBitsPerSample == 32) return 1;
    if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE && wf->cbSize >= 22) {
        const WAVEFORMATEXTENSIBLE *ext = (const WAVEFORMATEXTENSIBLE *)wf;
        if (memcmp(&ext->SubFormat, &KSDATAFORMAT_SUBTYPE_IEEE_FLOAT_L, sizeof(GUID)) == 0 &&
            wf->wBitsPerSample == 32) {
            return 1;
        }
    }
    return 0;
}

static int fmt_is_pcm16(const WAVEFORMATEX *wf) {
    if (wf->wFormatTag == WAVE_FORMAT_PCM && wf->wBitsPerSample == 16) return 1;
    if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE && wf->cbSize >= 22) {
        const WAVEFORMATEXTENSIBLE *ext = (const WAVEFORMATEXTENSIBLE *)wf;
        if (memcmp(&ext->SubFormat, &KSDATAFORMAT_SUBTYPE_PCM_L, sizeof(GUID)) == 0 &&
            wf->wBitsPerSample == 16) {
            return 1;
        }
    }
    return 0;
}

/* Convert captured WASAPI packet into interleaved stereo float32 */
static void convert_to_stereo_f32(const BYTE *src, uint32_t frames, const WAVEFORMATEX *wf,
                                  int is_silent, float *dst) {
    if (is_silent || !src) {
        memset(dst, 0, (size_t)frames * 2u * sizeof(float));
        return;
    }
    uint32_t ch = wf->nChannels;
    if (fmt_is_float32(wf)) {
        const float *fp = (const float *)src;
        if (ch == 2) {
            memcpy(dst, fp, (size_t)frames * 2u * sizeof(float));
        } else if (ch == 1) {
            for (uint32_t i = 0; i < frames; i++) {
                dst[i * 2u] = dst[i * 2u + 1u] = fp[i];
            }
        } else {
            for (uint32_t i = 0; i < frames; i++) {
                dst[i * 2u]      = fp[i * ch + 0];
                dst[i * 2u + 1u] = fp[i * ch + 1];
            }
        }
    } else if (fmt_is_pcm16(wf)) {
        const int16_t *sp = (const int16_t *)src;
        const float scale = 1.0f / 32768.0f;
        for (uint32_t i = 0; i < frames; i++) {
            float l = (float)sp[i * ch] * scale;
            float r = (ch >= 2) ? ((float)sp[i * ch + 1] * scale) : l;
            dst[i * 2u] = l;
            dst[i * 2u + 1u] = r;
        }
    } else {
        memset(dst, 0, (size_t)frames * 2u * sizeof(float));
    }
}

/* Convert interleaved stereo float32 into WASAPI render format (float32 or pcm16) */
static void convert_from_stereo_f32(const float *src, uint32_t frames, const WAVEFORMATEX *wf, BYTE *dst) {
    uint32_t ch = wf->nChannels;
    if (fmt_is_float32(wf)) {
        float *fp = (float *)dst;
        if (ch == 2) {
            memcpy(fp, src, (size_t)frames * 2u * sizeof(float));
        } else if (ch == 1) {
            for (uint32_t i = 0; i < frames; i++) fp[i] = 0.5f * (src[i * 2u] + src[i * 2u + 1u]);
        } else {
            memset(fp, 0, (size_t)frames * ch * sizeof(float));
            for (uint32_t i = 0; i < frames; i++) {
                fp[i * ch + 0] = src[i * 2u];
                fp[i * ch + 1] = src[i * 2u + 1u];
            }
        }
    } else if (fmt_is_pcm16(wf)) {
        int16_t *sp = (int16_t *)dst;
        memset(sp, 0, (size_t)frames * ch * sizeof(int16_t));
        for (uint32_t i = 0; i < frames; i++) {
            float l = src[i * 2u];
            float r = src[i * 2u + 1u];
            if (l > 1.0f) l = 1.0f; else if (l < -1.0f) l = -1.0f;
            if (r > 1.0f) r = 1.0f; else if (r < -1.0f) r = -1.0f;
            sp[i * ch + 0] = (int16_t)(l * 32767.0f);
            if (ch >= 2) sp[i * ch + 1] = (int16_t)(r * 32767.0f);
        }
    } else {
        memset(dst, 0, (size_t)frames * wf->nBlockAlign);
    }
}

/* ==================== Windows -> Linux Playback Thread (WASAPI IAudioClient3 Loopback) ==================== */

static int run_playback_session(IMMDeviceEnumerator *en) {
    IMMDevice *dev = NULL;
    IAudioClient3 *anchor3 = NULL;
    IAudioClient  *anchor  = NULL;
    IAudioRenderClient *anchor_rc = NULL;
    IAudioClient  *loop_ac = NULL;
    IAudioCaptureClient *cap_cli = NULL;
    WAVEFORMATEX *mix = NULL;
    HANDLE ev = NULL;
    float *tmp = NULL;
    int rc = -1;

    if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev)) || !dev) {
        goto cleanup;
    }

    char dname[128];
    read_device_friendly_name(dev, dname, sizeof(dname));
    snprintf(g_ashm->win_play_device, sizeof(g_ashm->win_play_device), "%s", dname);

    /* 1. Low-latency silent IAudioClient3 anchor: pulls Windows audio engine down to minPeriodInFrames
     *    (typically 128 frames = 2.67ms instead of 10ms) and keeps loopback clock pumping smoothly. */
    uint32_t actual_period = 480;
    if (SUCCEEDED(IMMDevice_Activate(dev, &IID_IAudioClient3_L, CLSCTX_ALL, NULL, (void **)&anchor3)) && anchor3) {
        if (SUCCEEDED(IAudioClient3_GetMixFormat(anchor3, &mix)) && mix) {
            UINT32 defP = 0, fundP = 0, minP = 0, maxP = 0;
            if (SUCCEEDED(IAudioClient3_GetSharedModeEnginePeriod(anchor3, mix, &defP, &fundP, &minP, &maxP)) && minP > 0) {
                if (SUCCEEDED(IAudioClient3_InitializeSharedAudioStream(anchor3, 0, minP, mix, NULL))) {
                    actual_period = minP;
                    UINT32 buf_f = 0;
                    if (SUCCEEDED(IAudioClient3_GetBufferSize(anchor3, &buf_f)) &&
                        SUCCEEDED(IAudioClient3_GetService(anchor3, &IID_IAudioRenderClient_L, (void **)&anchor_rc)) && anchor_rc) {
                        BYTE *pbuf = NULL;
                        if (SUCCEEDED(IAudioRenderClient_GetBuffer(anchor_rc, buf_f, &pbuf))) {
                            IAudioRenderClient_ReleaseBuffer(anchor_rc, buf_f, AUDCLNT_BUFFERFLAGS_SILENT);
                        }
                    }
                    IAudioClient3_Start(anchor3);
                }
            }
        }
    }
    if (!mix) {
        /* Fallback for Win7 or endpoints without IAudioClient3 */
        if (FAILED(IMMDevice_Activate(dev, &IID_IAudioClient_L, CLSCTX_ALL, NULL, (void **)&anchor)) || !anchor) goto cleanup;
        if (FAILED(IAudioClient_GetMixFormat(anchor, &mix)) || !mix) goto cleanup;
        actual_period = mix->nSamplesPerSec / 100u; /* 10 ms */
        if (SUCCEEDED(IAudioClient_Initialize(anchor, AUDCLNT_SHAREMODE_SHARED, 0, 100000, 0, mix, NULL))) {
            UINT32 buf_f = 0;
            if (SUCCEEDED(IAudioClient_GetBufferSize(anchor, &buf_f)) &&
                SUCCEEDED(IAudioClient_GetService(anchor, &IID_IAudioRenderClient_L, (void **)&anchor_rc)) && anchor_rc) {
                BYTE *pbuf = NULL;
                if (SUCCEEDED(IAudioRenderClient_GetBuffer(anchor_rc, buf_f, &pbuf))) {
                    IAudioRenderClient_ReleaseBuffer(anchor_rc, buf_f, AUDCLNT_BUFFERFLAGS_SILENT);
                }
            }
            IAudioClient_Start(anchor);
        }
    }

    /* 2. Open WASAPI Loopback capture on the exact same render endpoint */
    if (FAILED(IMMDevice_Activate(dev, &IID_IAudioClient_L, CLSCTX_ALL, NULL, (void **)&loop_ac)) || !loop_ac) {
        goto cleanup;
    }

    int use_event = 0;
    ev = CreateEventW(NULL, FALSE, FALSE, NULL);
    HRESULT hr = E_FAIL;
    if (ev) {
        hr = IAudioClient_Initialize(loop_ac, AUDCLNT_SHAREMODE_SHARED,
                                     AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                     0, 0, mix, NULL);
        if (SUCCEEDED(hr)) {
            if (SUCCEEDED(IAudioClient_SetEventHandle(loop_ac, ev))) {
                use_event = 1;
            }
        }
    }
    if (!use_event) {
        hr = IAudioClient_Initialize(loop_ac, AUDCLNT_SHAREMODE_SHARED,
                                     AUDCLNT_STREAMFLAGS_LOOPBACK,
                                     200000, 0, mix, NULL);
        if (FAILED(hr)) goto cleanup;
    }

    if (FAILED(IAudioClient_GetService(loop_ac, &IID_IAudioCaptureClient_L, (void **)&cap_cli)) || !cap_cli) {
        goto cleanup;
    }

    tmp = (float *)malloc((size_t)NT_AUDIO_RING_FRAMES * 2u * sizeof(float));
    if (!tmp) goto cleanup;

    /* Publish stream metadata & bump generation counter */
    __atomic_store_n(&g_ashm->play.sample_rate, mix->nSamplesPerSec, __ATOMIC_RELAXED);
    __atomic_store_n(&g_ashm->play.channels, NT_AUDIO_CHANNELS, __ATOMIC_RELAXED);
    __atomic_store_n(&g_ashm->play.period_frames, actual_period, __ATOMIC_RELAXED);
    __atomic_add_fetch(&g_ashm->play.stream_gen, 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_ashm->play.active, 1u, __ATOMIC_RELEASE);

    if (FAILED(IAudioClient_Start(loop_ac))) goto cleanup;

    rc = 0;
    while (!g_audio_stop && v1_audio_host_active()) {
        __atomic_add_fetch(&g_ashm->agent_heartbeat, 1u, __ATOMIC_RELAXED);

        /* Keep silent anchor fed so engine stays locked at low latency */
        if (anchor_rc) {
            UINT32 pad = 0, bsz = 0;
            if (anchor3) {
                if (SUCCEEDED(IAudioClient3_GetCurrentPadding(anchor3, &pad)) &&
                    SUCCEEDED(IAudioClient3_GetBufferSize(anchor3, &bsz)) && bsz > pad) {
                    BYTE *pb = NULL;
                    if (SUCCEEDED(IAudioRenderClient_GetBuffer(anchor_rc, bsz - pad, &pb))) {
                        IAudioRenderClient_ReleaseBuffer(anchor_rc, bsz - pad, AUDCLNT_BUFFERFLAGS_SILENT);
                    }
                }
            } else if (anchor) {
                if (SUCCEEDED(IAudioClient_GetCurrentPadding(anchor, &pad)) &&
                    SUCCEEDED(IAudioClient_GetBufferSize(anchor, &bsz)) && bsz > pad) {
                    BYTE *pb = NULL;
                    if (SUCCEEDED(IAudioRenderClient_GetBuffer(anchor_rc, bsz - pad, &pb))) {
                        IAudioRenderClient_ReleaseBuffer(anchor_rc, bsz - pad, AUDCLNT_BUFFERFLAGS_SILENT);
                    }
                }
            }
        }

        if (use_event) {
            WaitForSingleObject(ev, 20);
        } else {
            Sleep(1);
        }

        for (;;) {
            UINT32 pkt_len = 0;
            hr = IAudioCaptureClient_GetNextPacketSize(cap_cli, &pkt_len);
            if (FAILED(hr)) { rc = -1; goto stop_loop; }
            if (pkt_len == 0) break;

            BYTE *data = NULL;
            UINT32 nframes = 0;
            DWORD flags = 0;
            hr = IAudioCaptureClient_GetBuffer(cap_cli, &data, &nframes, &flags, NULL, NULL);
            if (FAILED(hr)) { rc = -1; goto stop_loop; }

            if (nframes > 0) {
                uint32_t take = (nframes < NT_AUDIO_RING_FRAMES) ? nframes : (NT_AUDIO_RING_FRAMES - 1u);
                if (take > actual_period && take <= 2048u) {
                    actual_period = take;
                    __atomic_store_n(&g_ashm->play.period_frames, actual_period, __ATOMIC_RELEASE);
                }
                int silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) ? 1 : 0;
                convert_to_stereo_f32(data, take, mix, silent, tmp);
                nt_ring_write(&g_ashm->play, g_ashm->play_buf, tmp, take);
            }
            IAudioCaptureClient_ReleaseBuffer(cap_cli, nframes);
        }
    }

stop_loop:
    IAudioClient_Stop(loop_ac);
    __atomic_store_n(&g_ashm->play.active, 0u, __ATOMIC_RELEASE);

cleanup:
    if (anchor3) { IAudioClient3_Stop(anchor3); IAudioClient3_Release(anchor3); }
    if (anchor)  { IAudioClient_Stop(anchor);   IAudioClient_Release(anchor); }
    if (anchor_rc) IAudioRenderClient_Release(anchor_rc);
    if (cap_cli) IAudioCaptureClient_Release(cap_cli);
    if (loop_ac) IAudioClient_Release(loop_ac);
    if (dev)     IMMDevice_Release(dev);
    if (mix)     CoTaskMemFree(mix);
    if (ev)      CloseHandle(ev);
    free(tmp);
    return rc;
}

static DWORD WINAPI audio_play_thread(LPVOID arg) {
    (void)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    DWORD task_idx = 0;
    HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_idx);

    IMMDeviceEnumerator *en = NULL;
    if (SUCCEEDED(CoCreateInstance(&CLSID_MMDeviceEnumerator_L, NULL, CLSCTX_ALL,
                                   &IID_IMMDeviceEnumerator_L, (void **)&en)) && en) {
        while (!g_audio_stop) {
            if (!v1_audio_host_active()) {
                __atomic_store_n(&g_ashm->play.active, 0u, __ATOMIC_RELEASE);
                __atomic_add_fetch(&g_ashm->agent_heartbeat, 1u, __ATOMIC_RELAXED);
                Sleep(200);
                continue;
            }
            run_playback_session(en);
            if (!g_audio_stop) Sleep(500);
        }
        IMMDeviceEnumerator_Release(en);
    }

    if (mmcss) AvRevertMmThreadCharacteristics(mmcss);
    CoUninitialize();
    return 0;
}

/* ==================== Linux -> Windows Microphone Thread (Virtual Audio Cable Render) ==================== */

static int stristr_ascii(const char *hay, const char *needle) {
    if (!hay || !needle || !needle[0]) return 0;
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == nlen) return 1;
    }
    return 0;
}

static IMMDevice *find_virtual_cable_render(IMMDeviceEnumerator *en, char *out_name, size_t cap) {
    out_name[0] = '\0';
    IMMDeviceCollection *col = NULL;
    if (FAILED(IMMDeviceEnumerator_EnumAudioEndpoints(en, eRender, DEVICE_STATE_ACTIVE, &col)) || !col) {
        return NULL;
    }
    UINT count = 0;
    IMMDeviceCollection_GetCount(col, &count);
    IMMDevice *found = NULL;
    for (UINT i = 0; i < count; i++) {
        IMMDevice *d = NULL;
        if (FAILED(IMMDeviceCollection_Item(col, i, &d)) || !d) continue;
        char nm[128];
        read_device_friendly_name(d, nm, sizeof(nm));
        if (stristr_ascii(nm, "cable input") ||
            stristr_ascii(nm, "vb-audio") ||
            stristr_ascii(nm, "virtual audio") ||
            stristr_ascii(nm, "nt-seamless mic")) {
            snprintf(out_name, cap, "%s", nm);
            found = d;
            break;
        }
        IMMDevice_Release(d);
    }
    IMMDeviceCollection_Release(col);
    return found;
}

static void run_vcable_mic_session(IMMDevice *dev) {
    IAudioClient3 *ac3 = NULL;
    IAudioClient  *ac  = NULL;
    IAudioRenderClient *rc = NULL;
    WAVEFORMATEX *mix = NULL;
    HANDLE ev = CreateEventW(NULL, FALSE, FALSE, NULL);
    float *tmp = NULL;
    uint32_t period = 480;

    if (!ev) goto done;

    if (SUCCEEDED(IMMDevice_Activate(dev, &IID_IAudioClient3_L, CLSCTX_ALL, NULL, (void **)&ac3)) && ac3) {
        if (SUCCEEDED(IAudioClient3_GetMixFormat(ac3, &mix)) && mix) {
            UINT32 defP = 0, fundP = 0, minP = 0, maxP = 0;
            if (SUCCEEDED(IAudioClient3_GetSharedModeEnginePeriod(ac3, mix, &defP, &fundP, &minP, &maxP)) && minP > 0) {
                if (SUCCEEDED(IAudioClient3_InitializeSharedAudioStream(ac3, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, minP, mix, NULL))) {
                    period = minP;
                    IAudioClient3_SetEventHandle(ac3, ev);
                    IAudioClient3_GetService(ac3, &IID_IAudioRenderClient_L, (void **)&rc);
                }
            }
        }
    }
    if (!rc) {
        if (ac3) { IAudioClient3_Release(ac3); ac3 = NULL; }
        if (mix) { CoTaskMemFree(mix); mix = NULL; }
        if (FAILED(IMMDevice_Activate(dev, &IID_IAudioClient_L, CLSCTX_ALL, NULL, (void **)&ac)) || !ac) goto done;
        if (FAILED(IAudioClient_GetMixFormat(ac, &mix)) || !mix) goto done;
        period = mix->nSamplesPerSec / 100u;
        if (FAILED(IAudioClient_Initialize(ac, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 100000, 0, mix, NULL))) goto done;
        IAudioClient_SetEventHandle(ac, ev);
        if (FAILED(IAudioClient_GetService(ac, &IID_IAudioRenderClient_L, (void **)&rc)) || !rc) goto done;
    }

    UINT32 buf_frames = 0;
    if (ac3) IAudioClient3_GetBufferSize(ac3, &buf_frames);
    else     IAudioClient_GetBufferSize(ac, &buf_frames);
    if (buf_frames == 0) goto done;

    tmp = (float *)malloc((size_t)buf_frames * 2u * sizeof(float));
    if (!tmp) goto done;

    NtAudioResampler rs;
    nt_resampler_init(&rs);
    nt_ring_reset(&g_ashm->cap);

    if (ac3) IAudioClient3_Start(ac3);
    else     IAudioClient_Start(ac);
    __atomic_store_n(&g_ashm->win_mic_active, 1u, __ATOMIC_RELEASE);

    while (!g_audio_stop) {
        uint32_t mode = __atomic_load_n(&g_ashm->requested_mic_mode, __ATOMIC_ACQUIRE);
        if (mode == NT_AUDIO_MIC_RDP_AUDIN || mode == NT_AUDIO_MIC_OFF) break;

        WaitForSingleObject(ev, 25);
        UINT32 pad = 0;
        HRESULT hr = ac3 ? IAudioClient3_GetCurrentPadding(ac3, &pad)
                         : IAudioClient_GetCurrentPadding(ac, &pad);
        if (FAILED(hr)) break;
        if (pad >= buf_frames) continue;
        UINT32 avail = buf_frames - pad;

        BYTE *dst = NULL;
        hr = IAudioRenderClient_GetBuffer(rc, avail, &dst);
        if (FAILED(hr)) break;

        uint32_t cap_active = __atomic_load_n(&g_ashm->cap.active, __ATOMIC_ACQUIRE);
        uint32_t in_rate = __atomic_load_n(&g_ashm->cap.sample_rate, __ATOMIC_ACQUIRE);
        if (cap_active && in_rate >= 8000) {
            uint32_t target = period * 2u;
            if (target < 128u) target = 128u;
            nt_resampler_pull(&rs, &g_ashm->cap, g_ashm->cap_buf,
                              in_rate, mix->nSamplesPerSec, target, avail,
                              tmp, NULL, NULL);
            convert_from_stereo_f32(tmp, avail, mix, dst);
            IAudioRenderClient_ReleaseBuffer(rc, avail, 0);
        } else {
            IAudioRenderClient_ReleaseBuffer(rc, avail, AUDCLNT_BUFFERFLAGS_SILENT);
        }
    }

    if (ac3) IAudioClient3_Stop(ac3);
    else     IAudioClient_Stop(ac);

done:
    __atomic_store_n(&g_ashm->win_mic_active, 0u, __ATOMIC_RELEASE);
    if (rc)  IAudioRenderClient_Release(rc);
    if (ac3) IAudioClient3_Release(ac3);
    if (ac)  IAudioClient_Release(ac);
    if (mix) CoTaskMemFree(mix);
    if (ev)  CloseHandle(ev);
    free(tmp);
}

static DWORD WINAPI audio_cap_thread(LPVOID arg) {
    (void)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    DWORD task_idx = 0;
    HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_idx);

    IMMDeviceEnumerator *en = NULL;
    if (SUCCEEDED(CoCreateInstance(&CLSID_MMDeviceEnumerator_L, NULL, CLSCTX_ALL,
                                   &IID_IMMDeviceEnumerator_L, (void **)&en)) && en) {
        while (!g_audio_stop) {
            if (!v1_audio_host_active()) {
                __atomic_store_n(&g_ashm->win_mic_active, 0u, __ATOMIC_RELEASE);
                Sleep(200);
                continue;
            }
            uint32_t mode = __atomic_load_n(&g_ashm->requested_mic_mode, __ATOMIC_ACQUIRE);
            if (mode == NT_AUDIO_MIC_RDP_AUDIN || mode == NT_AUDIO_MIC_OFF) {
                __atomic_store_n(&g_ashm->win_mic_active, 0u, __ATOMIC_RELEASE);
                Sleep(150);
                continue;
            }
            char vname[128];
            IMMDevice *vdev = find_virtual_cable_render(en, vname, sizeof(vname));
            if (vdev) {
                snprintf(g_ashm->win_vcable_device, sizeof(g_ashm->win_vcable_device), "%s", vname);
                __atomic_store_n(&g_ashm->win_vcable_found, 1u, __ATOMIC_RELEASE);
                run_vcable_mic_session(vdev);
                IMMDevice_Release(vdev);
            } else {
                g_ashm->win_vcable_device[0] = '\0';
                __atomic_store_n(&g_ashm->win_vcable_found, 0u, __ATOMIC_RELEASE);
                __atomic_store_n(&g_ashm->win_mic_active, 0u, __ATOMIC_RELEASE);
            }
            if (!g_audio_stop) Sleep(500);
        }
        IMMDeviceEnumerator_Release(en);
    }

    if (mmcss) AvRevertMmThreadCharacteristics(mmcss);
    CoUninitialize();
    return 0;
}

void nt_audio_start(uint8_t *ivshmem_base) {
    if (!ivshmem_base || g_ashm) return;
    g_ashm = (NtAudioShm *)(ivshmem_base + NT_AUDIO_SHM_OFFSET);
    g_audio_stop = 0;

    /* Preserve host-side settings (requested_mic_mode / target_latency_ms) if already initialized */
    if (__atomic_load_n(&g_ashm->magic, __ATOMIC_ACQUIRE) != NT_AUDIO_MAGIC ||
        __atomic_load_n(&g_ashm->version, __ATOMIC_ACQUIRE) != NT_AUDIO_VERSION) {
        memset(g_ashm, 0, sizeof(*g_ashm));
        __atomic_store_n(&g_ashm->version, NT_AUDIO_VERSION, __ATOMIC_RELAXED);
        __atomic_store_n(&g_ashm->magic, NT_AUDIO_MAGIC, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&g_ashm->agent_pid, (uint32_t)GetCurrentProcessId(), __ATOMIC_RELEASE);

    g_play_th = CreateThread(NULL, 0, audio_play_thread, NULL, 0, NULL);
    g_cap_th  = CreateThread(NULL, 0, audio_cap_thread, NULL, 0, NULL);
}

void nt_audio_stop(void) {
    if (!g_ashm) return;
    g_audio_stop = 1;
    if (g_play_th) { WaitForSingleObject(g_play_th, 1500); CloseHandle(g_play_th); g_play_th = NULL; }
    if (g_cap_th)  { WaitForSingleObject(g_cap_th, 1500);  CloseHandle(g_cap_th);  g_cap_th  = NULL; }
    __atomic_store_n(&g_ashm->agent_pid, 0u, __ATOMIC_RELEASE);
    g_ashm = NULL;
}
