#include "shm_agent_internal.h"

void get_visible_rect(HWND hwnd, RECT *out_vis, RECT *out_full) {
    GetWindowRect(hwnd, out_full);
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, out_vis, sizeof(*out_vis)))) {
        *out_vis = *out_full;
    }
    if (out_vis->left < out_full->left) out_vis->left = out_full->left;
    if (out_vis->top < out_full->top) out_vis->top = out_full->top;
    if (out_vis->right > out_full->right) out_vis->right = out_full->right;
    if (out_vis->bottom > out_full->bottom) out_vis->bottom = out_full->bottom;
}

/* Validate DWM extended frame insets against 1ms GetWindowRect vs DWMWA_EXTENDED_FRAME_BOUNDS
 * races during live async move/resize (where full.bottom leads vis.bottom by delta-Y, creating
 * bogus margins like (9,0,9,10), (9,0,9,0), or (0,0,0,52)).
 * Standard Win10/11 DWM frames are (0,0,0,0) borderless, (B,0,B,B) normal, or (B,B,B,B) maximized. */
int is_valid_dwm_inset(int ml, int mt, int mr, int mb) {
    if (ml != mr || ml < 0 || ml > 32 || mt < 0 || mt > 32 || mb < 0 || mb > 32)
        return 0;
    if (ml == 0)
        return (mt == 0 && mb == 0);
    return (mb == ml && (mt == 0 || mt == ml));
}

void apply_desired_geom_for_slot(CaptureSlot *cs) {
    HWND hwnd = (HWND)(uintptr_t)cs->hwnd;
    if (!IsWindow(hwnd) || !IsWindowVisible(hwnd) || IsIconic(hwnd)) return;

    /* Find Linux's desired geometry entry for this HWND */
    NtShmDesiredGeom *dg = NULL;
    for (uint32_t i = 0; i < NT_SHM_MAX_SLOTS; i++) {
        if (__atomic_load_n(&g_hdr->desired[i].hwnd, __ATOMIC_ACQUIRE) == cs->hwnd) {
            dg = &g_hdr->desired[i];
            break;
        }
    }
    if (dg) {
        uint32_t gen = __atomic_load_n(&dg->gen, __ATOMIC_ACQUIRE);
        if (gen != 0 && gen != cs->pending_gen) {
            if (gen < cs->applied_gen) cs->applied_gen = 0;
            cs->target_x     = dg->x;
            cs->target_y     = dg->y;
            cs->target_w     = dg->w;
            cs->target_h     = dg->h;
            cs->target_flags = dg->flags;
            cs->pending_gen  = gen;
            cs->swp_issued   = 0;
            cs->stable_ticks = 0;
            if (cs->resize_dirty) {
                cs->last_resize_ms = GetTickCount();
            }
            dtelem("WIN_DESIRED_GEN hwnd=0x%x gen=%u target=(%d,%d %dx%d) max=%u",
                   cs->hwnd, gen, cs->target_x, cs->target_y, cs->target_w, cs->target_h,
                   (cs->target_flags & NT_SHM_STATE_MAXIMIZED) ? 1u : 0u);
        }
    }

    RECT raw_vis, full;
    GetWindowRect(hwnd, &full);
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &raw_vis, sizeof(raw_vis)))) {
        raw_vis = full;
    }
    int cur_fw = full.right - full.left;
    int cur_fh = full.bottom - full.top;
    if (cs->swp_in_flight) {
        DWORD now_ms = GetTickCount();
        int frame_reached = (abs(cs->last_w - cs->sent_vw) <= 4 && abs(cs->last_h - cs->sent_vh) <= 4);
        int frame_changed = (cs->last_w != cs->pre_swp_vw || cs->last_h != cs->pre_swp_vh);
        if (frame_reached || frame_changed || (now_ms - cs->sent_swp_ms) >= 120) {
            cs->swp_in_flight = 0;
        }
    }

    int zoomed = IsZoomed(hwnd) ? 1 : 0;
    if (!zoomed) {
        /* Guard against 1-frame SWP_ASYNCWINDOWPOS / drag race where GetWindowRect leads
         * DWMWA_EXTENDED_FRAME_BOUNDS, producing asymmetric or vertical-lagged bogus margins! */
        int rml = raw_vis.left - full.left;
        int rmt = raw_vis.top - full.top;
        int rmr = full.right - raw_vis.right;
        int rmb = full.bottom - raw_vis.bottom;
        if (is_valid_dwm_inset(rml, rmt, rmr, rmb)) {
            cs->norm_ml = rml;
            cs->norm_mt = rmt;
            cs->norm_mr = rmr;
            cs->norm_mb = rmb;
            cs->has_norm_margins = 1;
        }
    }

    if (cs->pending_gen <= cs->applied_gen) return;

    int want_max = (cs->target_flags & NT_SHM_STATE_MAXIMIZED) ? 1 : 0;
    if (want_max) {
        if (!zoomed && cs->swp_issued == 0) {
            /* If target maximize is on another monitor, move window onto that monitor first */
            POINT tpt = { cs->target_x + cs->target_w / 2, cs->target_y + cs->target_h / 2 };
            HMONITOR hm_cur = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            HMONITOR hm_tgt = MonitorFromPoint(tpt, MONITOR_DEFAULTTONEAREST);
            if (hm_cur != hm_tgt) {
                SetWindowPos(hwnd, NULL, cs->target_x + 40, cs->target_y + 40, 0, 0,
                             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
            }
            ShowWindowAsync(hwnd, SW_MAXIMIZE);
            cs->swp_issued = 1;
            cs->swp_in_flight = 0;
            dtelem("WIN_APPLY_MAX hwnd=0x%x gen=%u", cs->hwnd, cs->pending_gen);
        }
    } else {
        if (zoomed) {
            if (cs->swp_issued == 0) {
                ShowWindowAsync(hwnd, SW_RESTORE);
                cs->swp_issued = 1;
                cs->swp_in_flight = 0;
                dtelem("WIN_APPLY_RESTORE hwnd=0x%x gen=%u", cs->hwnd, cs->pending_gen);
            }
        } else if (cs->swp_issued != 2) {
            int ml = cs->has_norm_margins ? cs->norm_ml : 0;
            int mt = cs->has_norm_margins ? cs->norm_mt : 0;
            int mr = cs->has_norm_margins ? cs->norm_mr : 0;
            int mb = cs->has_norm_margins ? cs->norm_mb : 0;
            int fx = cs->target_x - ml;
            int fy = cs->target_y - mt;
            int fw = cs->target_w + ml + mr;
            int fh = cs->target_h + mt + mb;
            UINT swp_flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS;
            int is_resize = (fw != cur_fw || fh != cur_fh);
            if (!is_resize) {
                /* Pure translation: never trigger spurious WM_SIZE / Vulkan swapchain recreate! */
                swp_flags |= SWP_NOSIZE;
            }
            if (cs->swp_in_flight) {
                /* Coalesce rapid resize requests while previous SWP_ASYNCWINDOWPOS is still in flight
                 * so slow-repainting apps NEVER accumulate a multi-second FIFO backlog! */
                return;
            }
            SetWindowPos(hwnd, NULL, fx, fy, fw, fh, swp_flags);
            cs->swp_issued = 2;
            cs->swp_frames = 0;
            cs->stable_ticks = 0;
            if (is_resize) {
                cs->swp_in_flight = 1;
                cs->pre_swp_vw = cs->last_w;
                cs->pre_swp_vh = cs->last_h;
                cs->sent_vw = cs->target_w;
                cs->sent_vh = cs->target_h;
                cs->sent_swp_ms = GetTickCount();
                cs->resize_dirty = 1;
                cs->last_resize_ms = cs->sent_swp_ms;
            }
            dtelem("WIN_APPLY_SWP hwnd=0x%x gen=%u vis=(%d,%d %dx%d) full=(%d,%d %dx%d) m=(%d,%d,%d,%d)",
                   cs->hwnd, cs->pending_gen, cs->target_x, cs->target_y, cs->target_w, cs->target_h,
                   fx, fy, fw, fh, ml, mt, mr, mb);
        }
    }
}

uint32_t evaluate_applied_gen(CaptureSlot *cs, HWND hwnd, int win_x, int win_y, int vw, int vh, int has_new_frame) {
    if (cs->pending_gen <= cs->applied_gen) return cs->applied_gen;
    int zoomed = IsZoomed(hwnd) ? 1 : 0;
    int want_max = (cs->target_flags & NT_SHM_STATE_MAXIMIZED) ? 1 : 0;
    if (zoomed != want_max) return cs->applied_gen;

    if (want_max) {
        int size_ok = (abs(vw - cs->target_w) <= 8 && abs(vh - cs->target_h) <= 8);
        if ((size_ok && has_new_frame) || (size_ok && cs->last_w == vw && cs->last_h == vh) ||
            (cs->swp_issued && has_new_frame && ++cs->stable_ticks >= 3)) {
            cs->applied_gen = cs->pending_gen;
            dtelem("WIN_COMMIT_GEN hwnd=0x%x gen=%u (MAX) actual=(%d,%d %dx%d)",
                   cs->hwnd, cs->applied_gen, win_x, win_y, vw, vh);
        }
    } else if (cs->swp_issued == 2) {
        int pos_ok  = (abs(win_x - cs->target_x) <= 2 && abs(win_y - cs->target_y) <= 2);
        int size_ok = (abs(vw - cs->target_w) <= 4 && abs(vh - cs->target_h) <= 4);
        int frame_ok = (has_new_frame || (cs->last_w == vw && cs->last_h == vh));
        if (pos_ok && size_ok && frame_ok) {
            cs->applied_gen = cs->pending_gen;
            dtelem("WIN_COMMIT_GEN hwnd=0x%x gen=%u (EXACT) actual=(%d,%d %dx%d)",
                   cs->hwnd, cs->applied_gen, win_x, win_y, vw, vh);
        } else if (pos_ok && win_x == cs->last_x && win_y == cs->last_y &&
                   vw == cs->last_w && vh == cs->last_h && ++cs->stable_ticks >= 20) {
            /* Clamped by app's WM_GETMINMAXINFO — commit so Linux doesn't stall */
            cs->applied_gen = cs->pending_gen;
            dtelem("WIN_COMMIT_GEN hwnd=0x%x gen=%u (CLAMPED) actual=(%d,%d %dx%d) target=(%d,%d %dx%d)",
                   cs->hwnd, cs->applied_gen, win_x, win_y, vw, vh,
                   cs->target_x, cs->target_y, cs->target_w, cs->target_h);
        } else if (has_new_frame && ++cs->swp_frames >= 4) {
            /* App programmatically moved/resized itself away right after SetWindowPos — never deadlock! */
            cs->applied_gen = cs->pending_gen;
            dtelem("WIN_COMMIT_GEN hwnd=0x%x gen=%u (OVERRIDDEN) actual=(%d,%d %dx%d) target=(%d,%d %dx%d)",
                   cs->hwnd, cs->applied_gen, win_x, win_y, vw, vh,
                   cs->target_x, cs->target_y, cs->target_w, cs->target_h);
        }
    }
    return cs->applied_gen;
}

#define NT_SHM_VIDEO_POOL_START  NT_SHM_HEADER_BYTES
#define NT_SHM_VIDEO_POOL_END    (122u * 1024u * 1024u) /* NT_AUDIO_SHM_OFFSET (121.9 MB video pool) */
#define NT_SHM_ALLOC_ALIGN       (256u * 1024u)         /* 256 KB granularity */

/* Exact O(N^2) first-fit interval allocator across the 121.9 MB IVSHMEM video pool.
 * Removes the legacy 10 MB per-window hard ceiling so 2K/4K and multi-monitor spanning
 * windows (e.g. 3489x978 = 13.6 MB, 3840x2160 = 33.2 MB) blit seamlessly over IVSHMEM. */
static int shm_pool_alloc(size_t need_bytes, int skip_idx, uint32_t *out_off, uint32_t *out_cap) {
    size_t cap_headroom = need_bytes + (need_bytes / 4u);
    if (cap_headroom < 2u * 1024u * 1024u) cap_headroom = 2u * 1024u * 1024u;
    cap_headroom = (cap_headroom + NT_SHM_ALLOC_ALIGN - 1u) & ~(size_t)(NT_SHM_ALLOC_ALIGN - 1u);
    size_t cap_exact = (need_bytes + NT_SHM_ALLOC_ALIGN - 1u) & ~(size_t)(NT_SHM_ALLOC_ALIGN - 1u);

    uint32_t starts[NT_SHM_MAX_SLOTS], ends[NT_SHM_MAX_SLOTS];
    int n = 0;
    for (int i = 0; i < (int)NT_SHM_MAX_SLOTS; i++) {
        if (i == skip_idx) continue;
        if (g_slots[i].shm_cap > 0) {
            starts[n] = g_slots[i].shm_off;
            ends[n]   = g_slots[i].shm_off + g_slots[i].shm_cap;
            n++;
        }
    }
    for (int i = 1; i < n; i++) {
        uint32_t ks = starts[i], ke = ends[i];
        int j = i - 1;
        while (j >= 0 && starts[j] > ks) {
            starts[j + 1] = starts[j];
            ends[j + 1]   = ends[j];
            j--;
        }
        starts[j + 1] = ks;
        ends[j + 1]   = ke;
    }

    for (int pass = 0; pass < 2; pass++) {
        size_t try_cap = (pass == 0) ? cap_headroom : cap_exact;
        if (try_cap == 0 || try_cap > (size_t)(NT_SHM_VIDEO_POOL_END - NT_SHM_VIDEO_POOL_START))
            continue;
        uint32_t cur = NT_SHM_VIDEO_POOL_START;
        for (int i = 0; i < n; i++) {
            if (starts[i] >= cur && (size_t)(starts[i] - cur) >= try_cap) {
                *out_off = cur;
                *out_cap = (uint32_t)try_cap;
                return 0;
            }
            if (ends[i] > cur) cur = ends[i];
        }
        if (NT_SHM_VIDEO_POOL_END >= cur && (size_t)(NT_SHM_VIDEO_POOL_END - cur) >= try_cap) {
            *out_off = cur;
            *out_cap = (uint32_t)try_cap;
            return 0;
        }
    }
    return -1;
}

void publish_frame_to_shm(int slot_idx, CaptureSlot *cs,
                                 const uint8_t *src, int src_stride,
                                 int vw, int vh, int win_x, int win_y) {
    if (vw <= 0 || vh <= 0) return;
    size_t row_bytes = (size_t)vw * 4u;
    size_t need_bytes = row_bytes * (size_t)vh;
    if (need_bytes == 0 || need_bytes > (size_t)(NT_SHM_VIDEO_POOL_END - NT_SHM_VIDEO_POOL_START))
        return;

    NtShmSlot *slot = &g_hdr->slots[slot_idx];
    int buf_moved = 0;
    uint32_t new_off = cs->shm_off;
    uint32_t new_cap = cs->shm_cap;
    int need_grow = (need_bytes > (size_t)cs->shm_cap || cs->shm_off < NT_SHM_VIDEO_POOL_START);
    int want_shrink = (!need_grow && cs->shm_cap > 12u * 1024u * 1024u &&
                       need_bytes * 3u < (size_t)cs->shm_cap &&
                       cs->pending_gen <= cs->applied_gen && !cs->swp_in_flight);
    if (need_grow || want_shrink) {
        if (shm_pool_alloc(need_bytes, -1, &new_off, &new_cap) < 0) {
            if (want_shrink) {
                new_off = cs->shm_off;
                new_cap = cs->shm_cap;
            } else if (shm_pool_alloc(need_bytes, slot_idx, &new_off, &new_cap) < 0) {
                logmsg("[shm] Pool OOM slot %d hwnd=0x%x (%dx%d = %.1f MB)",
                       slot_idx, cs->hwnd, vw, vh, (double)need_bytes / (1024.0 * 1024.0));
                return;
            }
        }
        if (new_off != cs->shm_off || new_cap != cs->shm_cap) {
            buf_moved = 1;
            logmsg("[shm] Pool alloc slot %d hwnd=0x%x (%dx%d -> %.1f MB @ 0x%x)",
                   slot_idx, cs->hwnd, vw, vh, (double)new_cap / (1024.0 * 1024.0), new_off);
        }
    }

    uint8_t *dst = g_shm_base + new_off;

    int full_redraw = (buf_moved || cs->last_w != vw || cs->last_h != vh ||
                       slot->hwnd != cs->hwnd || slot->data_offset != new_off);
    int dx0 = vw, dy0 = vh, dx1 = -1, dy1 = -1;

    if (full_redraw) {
        dx0 = 0; dy0 = 0; dx1 = vw - 1; dy1 = vh - 1;
    } else {
        int qwords = vw / 2;
        for (int y = 0; y < vh; y++) {
            const uint64_t *s64 = (const uint64_t *)(src + (size_t)y * (size_t)src_stride);
            const uint64_t *d64 = (const uint64_t *)(dst + (size_t)y * row_bytes);
            int row_min = -1, row_max = -1;
            for (int q = 0; q < qwords; q++) {
                if (s64[q] != d64[q]) { row_min = q * 2; break; }
            }
            if (row_min >= 0) {
                for (int q = qwords - 1; q >= row_min / 2; q--) {
                    if (s64[q] != d64[q]) { row_max = q * 2 + 1; break; }
                }
                if (row_max >= vw) row_max = vw - 1;
                if (y < dy0) dy0 = y;
                if (y > dy1) dy1 = y;
                if (row_min < dx0) dx0 = row_min;
                if (row_max > dx1) dx1 = row_max;
            } else if ((vw & 1) && ((const uint32_t *)s64)[vw - 1] != ((const uint32_t *)d64)[vw - 1]) {
                if (y < dy0) dy0 = y;
                if (y > dy1) dy1 = y;
                if (vw - 1 < dx0) dx0 = vw - 1;
                dx1 = vw - 1;
            }
        }
    }

    HWND hw_chk = (HWND)(uintptr_t)cs->hwnd;
    uint32_t new_app_gen = evaluate_applied_gen(cs, hw_chk, win_x, win_y, vw, vh, 1);
    uint32_t new_wstate = IsZoomed(hw_chk) ? NT_SHM_STATE_MAXIMIZED : NT_SHM_STATE_NORMAL;
    int pos_changed = (cs->last_x != win_x || cs->last_y != win_y);
    int meta_changed = (slot->applied_gen != new_app_gen || slot->win_state != new_wstate);
    if (dx1 < dx0 && !pos_changed && !meta_changed) return;

    uint32_t cur_seq = __atomic_load_n(&slot->seq, __ATOMIC_RELAXED);
    if (cur_seq & 1u) cur_seq++;
    __atomic_store_n(&slot->seq, cur_seq + 1u, __ATOMIC_RELEASE);

    if (dx1 >= dx0) {
        int dw = dx1 - dx0 + 1;
        size_t copy_bytes = (size_t)dw * 4;
        for (int y = dy0; y <= dy1; y++) {
            memcpy(dst + (size_t)y * row_bytes + (size_t)dx0 * 4,
                   src + (size_t)y * (size_t)src_stride + (size_t)dx0 * 4,
                   copy_bytes);
        }
        slot->dirty_x = (uint32_t)dx0;
        slot->dirty_y = (uint32_t)dy0;
        slot->dirty_w = (uint32_t)dw;
        slot->dirty_h = (uint32_t)(dy1 - dy0 + 1);
    } else {
        slot->dirty_x = 0; slot->dirty_y = 0; slot->dirty_w = 0; slot->dirty_h = 0;
    }

    slot->data_offset = new_off;
    slot->hwnd        = cs->hwnd;
    slot->win_x       = win_x;
    slot->win_y       = win_y;
    slot->width       = (uint32_t)vw;
    slot->height      = (uint32_t)vh;
    slot->stride      = (uint32_t)row_bytes;
    slot->format      = NT_SHM_FMT_BGRX32;
    slot->applied_gen = new_app_gen;
    slot->win_state   = new_wstate;

    __atomic_store_n(&slot->seq, cur_seq + 2u, __ATOMIC_RELEASE);
    __atomic_add_fetch(&g_hdr->global_frame_seq, 1u, __ATOMIC_RELEASE);
    cs->shm_off = new_off;
    cs->shm_cap = new_cap;

    if (cs->last_w != vw || cs->last_h != vh || cs->last_x != win_x || cs->last_y != win_y) {
        HWND hw = (HWND)(uintptr_t)cs->hwnd;
        RECT fr = {0, 0, 0, 0};
        GetWindowRect(hw, &fr);
        dtelem("WIN_RECT_CHG hwnd=0x%x vis=(%d,%d %dx%d) full=(%ld,%ld %ldx%ld) zoomed=%d iconic=%d",
               cs->hwnd, win_x, win_y, vw, vh, fr.left, fr.top, fr.right - fr.left, fr.bottom - fr.top,
               IsZoomed(hw) ? 1 : 0, IsIconic(hw) ? 1 : 0);
    }

    if (cs->last_w > 0 && cs->last_h > 0 && (cs->last_w != vw || cs->last_h != vh)) {
        cs->resize_dirty = 1;
        cs->last_resize_ms = GetTickCount();
    } else if (cs->resize_dirty && (cs->last_x != win_x || cs->last_y != win_y)) {
        cs->last_resize_ms = GetTickCount();
    }

    cs->last_w = vw; cs->last_h = vh;
    cs->last_x = win_x; cs->last_y = win_y;
}
