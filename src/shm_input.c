#include "shm_agent_internal.h"

static int is_already_top_normal_win(HWND target) {
    for (HWND h = GetWindow(target, GW_HWNDPREV); h != NULL; h = GetWindow(h, GW_HWNDPREV)) {
        if (!IsWindowVisible(h) || IsIconic(h)) continue;
        if (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) continue;
        RECT rc;
        if (!GetWindowRect(h, &rc) || (rc.right - rc.left) <= 1 || (rc.bottom - rc.top) <= 1) continue;
        /* Ignore windows owned by target (its own popups/dialogs stay above it) */
        if (GetWindow(h, GW_OWNER) == target) continue;
        return 0;
    }
    return 1;
}

static LRESULT CALLBACK park_wnd_proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    return DefWindowProcW(h, msg, w, l);
}

static HWND create_cursor_park_window(void) {
    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = park_wnd_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"NTSeamlessCursorPark";
    RegisterClassW(&wc);
    /* 1x1 topmost non-activating layered window with alpha=1/255: visually invisible,
     * yet catches Win32 mouse hit-testing so background Windows apps receive WM_MOUSELEAVE! */
    HWND h = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
        wc.lpszClassName, L"", WS_POPUP,
        0, 0, 1, 1, NULL, NULL, wc.hInstance, NULL);
    if (h) {
        SetLayeredWindowAttributes(h, 0, 1, LWA_ALPHA);
    }
    return h;
}

static HWND create_focus_sink_window(void) {
    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = park_wnd_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"NTSeamlessFocusSink";
    RegisterClassW(&wc);
    /* Offscreen 0x0 non-topmost non-layered tool window: receives foreground ONLY when
     * the user switches to a Linux window so Windows apps cleanly receive WM_ACTIVATE(WA_INACTIVE)
     * & WM_NCACTIVATE(FALSE) without any taskbar button, Alt+Tab entry, or overlay footprint. */
    HWND h = CreateWindowExW(
        WS_EX_TOOLWINDOW,
        wc.lpszClassName, L"", WS_POPUP,
        -32000, -32000, 0, 0, NULL, NULL, wc.hInstance, NULL);
    if (h) ShowWindow(h, SW_SHOWNA);
    return h;
}

DWORD WINAPI input_thread_proc(LPVOID arg) {
    (void)arg;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    /* Lazily created ONLY if client explicitly uses --cursor-park window (zero TOPMOST/LAYERED
     * overlay footprint in monitor or none modes for strict anti-cheat hygiene). */
    HWND park_hwnd = NULL;
    HWND focus_sink_hwnd = NULL;
    int cursor_parked = 0;

    uint32_t sendinput_moves = 0;
    DWORD last_stat_ms = GetTickCount();
    DWORD last_ev_ms   = last_stat_ms;
    uint32_t prev_host_act = 0;

    for (;;) {
        MSG pmsg;
        while (PeekMessageW(&pmsg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&pmsg);
            DispatchMessageW(&pmsg);
        }
        poll_ime_bridge();
        poll_cursor_sync();

        DWORD now = GetTickCount();
        uint32_t host_act = __atomic_load_n(&g_hdr->host_win_active, __ATOMIC_RELAXED);
        if (host_act && !prev_host_act) {
            last_ev_ms = now;
            g_last_input_ms = now;
            if (g_wake_main_evt) SetEvent(g_wake_main_evt);
        }
        prev_host_act = host_act;

        uint32_t ridx = __atomic_load_n(&g_hdr->input_read_idx, __ATOMIC_RELAXED);
        uint32_t widx = __atomic_load_n(&g_hdr->input_write_idx, __ATOMIC_ACQUIRE);
        if (ridx == widx) {
            if (sendinput_moves > 0 && (now - last_stat_ms >= 2000)) {
                logmsg("[input] last 2s: SendInput=%u", sendinput_moves);
                sendinput_moves = 0;
                last_stat_ms = now;
            }
            DWORD idle = now - last_ev_ms;
            DWORD slp = (!host_act && idle >= 2000) ? 50 : (idle >= 500 ? 16 : 1);
            Sleep(slp);
            continue;
        }
        last_ev_ms = now;
        g_last_input_ms = now;
        if (g_wake_main_evt) SetEvent(g_wake_main_evt);

        int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        if (vw <= 0) vw = 1920;
        if (vh <= 0) vh = 1080;

        while (ridx != widx) {
            NtShmMouseEvt ev = g_hdr->input_ring[ridx & (NT_SHM_INPUT_RING_SZ - 1u)];
            ridx++;
            __atomic_store_n(&g_hdr->input_read_idx, ridx, __ATOMIC_RELEASE);

            if (ev.kind == NT_SHM_MOUSE_PARK) {
                if (ev.data != 0) {
                    if (!park_hwnd) park_hwnd = create_cursor_park_window();
                    if (park_hwnd) {
                        POINT pt = { 0, 0 };
                        GetCursorPos(&pt);
                        SetWindowPos(park_hwnd, HWND_TOPMOST, pt.x, pt.y, 1, 1,
                                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
                        cursor_parked = 1;
                        /* Trigger immediate Win32 hit-test refresh -> WM_MOUSELEAVE on Win apps */
                        INPUT z;
                        ZeroMemory(&z, sizeof(z));
                        z.type = INPUT_MOUSE;
                        z.mi.dwFlags = MOUSEEVENTF_MOVE;
                        SendInput(1, &z, sizeof(INPUT));
                    }
                } else if (cursor_parked) {
                    if (park_hwnd) ShowWindow(park_hwnd, SW_HIDE);
                    cursor_parked = 0;
                }
                continue;
            }

            if (ev.kind == NT_SHM_MOUSE_RAISE) {
                HWND target = (HWND)(uintptr_t)(uint32_t)ev.x;
                if (!target && ev.data == 0) {
                    /* User focused a Linux window: deactivate the current Windows foreground window */
                    HWND fg = GetForegroundWindow();
                    if (fg && fg != focus_sink_hwnd) {
                        HWND hShell = GetShellWindow();
                        HWND hSink = (hShell && IsWindow(hShell)) ? hShell : NULL;
                        if (!hSink) {
                            if (!focus_sink_hwnd) focus_sink_hwnd = create_focus_sink_window();
                            hSink = focus_sink_hwnd;
                        }
                        if (hSink && fg != hSink && !SetForegroundWindow(hSink)) {
                            DWORD fg_tid = GetWindowThreadProcessId(fg, NULL);
                            DWORD my_tid = GetCurrentThreadId();
                            if (fg_tid && fg_tid != my_tid && AttachThreadInput(my_tid, fg_tid, TRUE)) {
                                SetForegroundWindow(hSink);
                                AttachThreadInput(my_tid, fg_tid, FALSE);
                            }
                        }
                    }
                    continue;
                }
                if (target && IsWindow(target) && IsWindowVisible(target) && !IsIconic(target)) {
                    if (!is_already_top_normal_win(target)) {
                        SetWindowPos(target, HWND_TOP, 0, 0, 0, 0,
                                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                    }
                    /* Never yank focus away from an owned child/overlay window (e.g. WMP floating
                     * transport bar or floating tool palette) back to its owner on intra-app clicks! */
                    HWND fg = GetForegroundWindow();
                    int same_family = (fg == target) || (fg && GetWindow(fg, GW_OWNER) == target);
                    if (ev.data != 0 && !same_family) {
                        SetForegroundWindow(target);
                    }
                }
                continue;
            }

            /* Auto-unpark cursor before any real mouse input so park_hwnd never swallows events */
            if (cursor_parked && ev.kind != NT_SHM_MOUSE_UP_NOMOVE) {
                if (park_hwnd) ShowWindow(park_hwnd, SW_HIDE);
                cursor_parked = 0;
            }

            if (ev.kind == NT_SHM_MOUSE_DOWN) {
                HWND fg_b = GetForegroundWindow();
                POINT wpt = { ev.x, ev.y };
                HWND hunder = WindowFromPoint(wpt);
                HWND htop = hunder ? GetAncestor(hunder, GA_ROOT) : fg_b;
                if (!htop) htop = fg_b;
                DWORD_PTR ht = 0;
                if (htop && SendMessageTimeoutW(htop, WM_NCHITTEST, 0,
                        MAKELPARAM(ev.x, ev.y), SMTO_ABORTIFHUNG, 15, &ht)) {
                    /* Publish instant WM_NCHITTEST result to Linux (<0.5ms!) for direct drag handoff */
                    g_hdr->last_down_hwnd = (uint32_t)(uintptr_t)htop;
                    g_hdr->last_down_ht   = (int32_t)ht;
                    g_hdr->last_down_x    = ev.x;
                    g_hdr->last_down_y    = ev.y;
                    __atomic_add_fetch(&g_hdr->last_down_seq, 1u, __ATOMIC_RELEASE);
                }
            }

            INPUT in;
            ZeroMemory(&in, sizeof(in));
            in.type = INPUT_MOUSE;
            if (ev.kind == NT_SHM_MOUSE_REL_MOVE) {
                /* Pure relative delta -> fires Win32 WM_INPUT Raw Input & 3D mouselook! */
                in.mi.dx = (LONG)ev.x;
                in.mi.dy = (LONG)ev.y;
                in.mi.dwFlags = MOUSEEVENTF_MOVE;
            } else if (ev.kind == NT_SHM_MOUSE_UP_NOMOVE) {
                /* Release mouse button WITHOUT moving cursor so xxxMoveSize exits at 0 delta! */
                if (ev.data == 1) in.mi.dwFlags = MOUSEEVENTF_LEFTUP;
                else if (ev.data == 2) in.mi.dwFlags = MOUSEEVENTF_MIDDLEUP;
                else if (ev.data == 3) in.mi.dwFlags = MOUSEEVENTF_RIGHTUP;
                else continue;
            } else {
                if (ev.x != INT32_MIN) {
                    in.mi.dx = (LONG)(((int64_t)(ev.x - vx) * 65536 + (vw / 2)) / vw);
                    in.mi.dy = (LONG)(((int64_t)(ev.y - vy) * 65536 + (vh / 2)) / vh);
                    in.mi.dwFlags = MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK | MOUSEEVENTF_MOVE;
                }

                if (ev.kind == NT_SHM_MOUSE_DOWN) {
                    if (ev.data == 1) in.mi.dwFlags |= MOUSEEVENTF_LEFTDOWN;
                    else if (ev.data == 2) in.mi.dwFlags |= MOUSEEVENTF_MIDDLEDOWN;
                    else if (ev.data == 3) in.mi.dwFlags |= MOUSEEVENTF_RIGHTDOWN;
                } else if (ev.kind == NT_SHM_MOUSE_UP) {
                    if (ev.data == 1) in.mi.dwFlags |= MOUSEEVENTF_LEFTUP;
                    else if (ev.data == 2) in.mi.dwFlags |= MOUSEEVENTF_MIDDLEUP;
                    else if (ev.data == 3) in.mi.dwFlags |= MOUSEEVENTF_RIGHTUP;
                } else if (ev.kind == NT_SHM_MOUSE_WHEEL) {
                    in.mi.dwFlags |= MOUSEEVENTF_WHEEL;
                    in.mi.mouseData = (DWORD)(INT32)ev.data;
                }
            }
            SendInput(1, &in, sizeof(INPUT));
            if (ev.kind == NT_SHM_MOUSE_MOVE) sendinput_moves++;
        }
    }
    return 0;
}
