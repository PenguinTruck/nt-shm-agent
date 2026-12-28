/*
 * nt-vsock-rdp.exe — Lightweight Windows AF_VSOCK <-> 127.0.0.1:3389 transparent relay.
 *
 * Allows Linux nt-rail-client (--vsock-cid <CID>) to connect to Windows native RDP RAIL
 * (TermService) completely over VirtIO-VSOCK with zero virtual NIC / virbr0 / DHCP IP
 * dependency (works even in --no-net air-gapped VMs) and zero TermService DLL injection.
 *
 * Build (Linux cross-compile):
 *   x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -mwindows -o nt-vsock-rdp.exe nt_vsock_rdp.c -lws2_32
 */
#define _WIN32_WINNT 0x0A00
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#define VMADDR_CID_ANY     0xFFFFFFFFu
#define DEFAULT_VSOCK_PORT 3389u
#define DEFAULT_RDP_PORT   3389u
#define PUMP_BUF_SIZE      65536

typedef struct {
    ADDRESS_FAMILY svm_family;
    USHORT         svm_reserved1;
    UINT           svm_port;
    UINT           svm_cid;
} SOCKADDR_VM;

typedef struct {
    SOCKET         src;
    SOCKET         dst;
    int            dst_is_vsock;
    volatile LONG *closed;
} PumpArgs;

typedef struct {
    SOCKET   vsock_fd;
    uint16_t target_port;
} ConnArgs;

static volatile LONG g_stop = 0;
static FILE         *g_log  = NULL;
static CRITICAL_SECTION g_log_lock;

static void log_msg(const char *fmt, ...) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    EnterCriticalSection(&g_log_lock);
    FILE *out = g_log ? g_log : stderr;
    fprintf(out, "[%02u:%02u:%02u.%03u] [nt-vsock-rdp] %s\n",
            st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, buf);
    fflush(out);
    LeaveCriticalSection(&g_log_lock);
}

static int send_all_sock(SOCKET s, const char *buf, int len, int is_vsock, volatile LONG *closed) {
    int off = 0;
    int retries = 0;
    while (off < len && !g_stop && !InterlockedCompareExchange(closed, 0, 0)) {
        int chunk = len - off;
        if (is_vsock && chunk > 8192) chunk = 8192;
        int n = send(s, buf + off, chunk, 0);
        if (n <= 0) {
            int err = WSAGetLastError();
            /* viosock can return STATUS_BUFFER_TOO_SMALL (0xC0000023) when ring is momentarily full */
            if ((err == WSAEINTR || err == WSAEWOULDBLOCK || err == WSAENOBUFS ||
                 err == WSAETIMEDOUT || (unsigned int)err == 0xC0000023u) && retries < 4000) {
                retries++;
                Sleep(1);
                continue;
            }
            return -1;
        }
        retries = 0;
        off += n;
    }
    return (off == len) ? 0 : -1;
}

static DWORD WINAPI pump_thread_proc(LPVOID param) {
    PumpArgs *pa = (PumpArgs *)param;
    char *buf = (char *)malloc(PUMP_BUF_SIZE);
    if (buf) {
        while (!g_stop && !InterlockedCompareExchange(pa->closed, 0, 0)) {
            int n = recv(pa->src, buf, PUMP_BUF_SIZE, 0);
            if (n > 0) {
                if (send_all_sock(pa->dst, buf, n, pa->dst_is_vsock, pa->closed) != 0) break;
            } else if (n == 0) {
                break;
            } else {
                int err = WSAGetLastError();
                if (err == WSAETIMEDOUT || err == WSAEINTR) {
                    continue;
                }
                if (err == WSAEWOULDBLOCK) {
                    Sleep(1);
                    continue;
                }
                break;
            }
        }
        free(buf);
    }
    InterlockedExchange(pa->closed, 1);
    shutdown(pa->dst, SD_SEND);
    return 0;
}

static SOCKET connect_local_rdp(uint16_t port) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return INVALID_SOCKET;
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one));
    struct sockaddr_in sin;
    ZeroMemory(&sin, sizeof(sin));
    sin.sin_family = AF_INET;
    sin.sin_port = htons(port);
    sin.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(s, (struct sockaddr *)&sin, sizeof(sin)) != 0) {
        closesocket(s);
        return INVALID_SOCKET;
    }
    return s;
}

static DWORD WINAPI conn_thread_proc(LPVOID param) {
    ConnArgs *ca = (ConnArgs *)param;
    SOCKET vsock_fd = ca->vsock_fd;
    uint16_t rdp_port = ca->target_port;
    free(ca);

    SOCKET tcp_fd = connect_local_rdp(rdp_port);
    if (tcp_fd == INVALID_SOCKET) {
        log_msg("Failed to connect 127.0.0.1:%u (err=%d)", (unsigned)rdp_port, WSAGetLastError());
        closesocket(vsock_fd);
        return 1;
    }

    /* Bounded recv timeout guarantees both worker threads exit cleanly within <=500ms
     * when the peer closes, even if viosock shutdown() does not wake a blocked recv(). */
    DWORD rcv_to = 500;
    setsockopt(vsock_fd, SOL_SOCKET, SO_RCVTIMEO, (const char *)&rcv_to, sizeof(rcv_to));
    setsockopt(tcp_fd,   SOL_SOCKET, SO_RCVTIMEO, (const char *)&rcv_to, sizeof(rcv_to));

    volatile LONG closed = 0;
    PumpArgs p1 = { .src = vsock_fd, .dst = tcp_fd,   .dst_is_vsock = 0, .closed = &closed };
    PumpArgs p2 = { .src = tcp_fd,   .dst = vsock_fd, .dst_is_vsock = 1, .closed = &closed };

    HANDLE h1 = CreateThread(NULL, 0, pump_thread_proc, &p1, 0, NULL);
    HANDLE h2 = CreateThread(NULL, 0, pump_thread_proc, &p2, 0, NULL);
    if (h1 && h2) {
        HANDLE hs[2] = { h1, h2 };
        WaitForMultipleObjects(2, hs, FALSE, INFINITE);
        InterlockedExchange(&closed, 1);
        shutdown(vsock_fd, SD_BOTH);
        shutdown(tcp_fd, SD_BOTH);
        /* Wait until BOTH threads exit before touching sockets or returning stack frame */
        WaitForMultipleObjects(2, hs, TRUE, INFINITE);
    } else {
        InterlockedExchange(&closed, 1);
        if (h1) WaitForSingleObject(h1, INFINITE);
        if (h2) WaitForSingleObject(h2, INFINITE);
    }
    if (h1) CloseHandle(h1);
    if (h2) CloseHandle(h2);
    closesocket(tcp_fd);
    closesocket(vsock_fd);
    return 0;
}

static SOCKET create_vsock_listener(uint32_t port) {
    DWORD len = 0;
    WSAEnumProtocolsW(NULL, NULL, &len);
    if (len == 0) return INVALID_SOCKET;
    WSAPROTOCOL_INFOW *protos = (WSAPROTOCOL_INFOW *)malloc(len);
    if (!protos) return INVALID_SOCKET;
    int count = WSAEnumProtocolsW(NULL, protos, &len);
    SOCKET s = INVALID_SOCKET;
    for (int i = 0; i < count; i++) {
        if (wcsstr(protos[i].szProtocol, L"Vsock") != NULL &&
            protos[i].iSocketType == SOCK_STREAM) {
            s = WSASocketW(protos[i].iAddressFamily, SOCK_STREAM, protos[i].iProtocol,
                           &protos[i], 0, 0);
            if (s == INVALID_SOCKET) continue;
            SOCKADDR_VM addr;
            ZeroMemory(&addr, sizeof(addr));
            addr.svm_family = (ADDRESS_FAMILY)protos[i].iAddressFamily;
            addr.svm_cid    = VMADDR_CID_ANY;
            addr.svm_port   = (UINT)port;
            if (bind(s, (struct sockaddr *)&addr, sizeof(addr)) == 0 &&
                listen(s, 16) == 0) {
                log_msg("Listening on AF_VSOCK port %u (family=%d) -> 127.0.0.1:%u",
                        (unsigned)port, (int)protos[i].iAddressFamily, (unsigned)DEFAULT_RDP_PORT);
                break;
            }
            log_msg("viosock bind/listen on port %u failed (err=%d)", (unsigned)port, WSAGetLastError());
            closesocket(s);
            s = INVALID_SOCKET;
        }
    }
    free(protos);
    return s;
}

int main(int argc, char **argv) {
    uint32_t vsock_port = DEFAULT_VSOCK_PORT;
    uint16_t target_port = DEFAULT_RDP_PORT;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--vsock-port") == 0 && i + 1 < argc) {
            vsock_port = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--target-port") == 0 && i + 1 < argc) {
            target_port = (uint16_t)strtoul(argv[++i], NULL, 10);
        }
    }

    /* Single-instance guard across re-runs */
    HANDLE mutex = CreateMutexA(NULL, FALSE, "Global\\NTSeamlessVsockRdpRelay");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        return 0;
    }

    InitializeCriticalSection(&g_log_lock);
    g_log = fopen("C:\\nt-seamless\\nt-vsock-rdp.log", "w");

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 1;

    while (!g_stop) {
        SOCKET srv = create_vsock_listener(vsock_port);
        if (srv == INVALID_SOCKET) {
            Sleep(2000);
            continue;
        }
        while (!g_stop) {
            SOCKADDR_VM peer;
            int plen = sizeof(peer);
            SOCKET cfd = accept(srv, (struct sockaddr *)&peer, &plen);
            if (cfd == INVALID_SOCKET) {
                int err = WSAGetLastError();
                if (err == WSAEINTR) continue;
                log_msg("accept failed (err=%d), reopening listener", err);
                break;
            }
            ConnArgs *ca = (ConnArgs *)malloc(sizeof(ConnArgs));
            if (!ca) {
                closesocket(cfd);
                continue;
            }
            ca->vsock_fd = cfd;
            ca->target_port = target_port;
            HANDLE h = CreateThread(NULL, 0, conn_thread_proc, ca, 0, NULL);
            if (h) CloseHandle(h);
            else { free(ca); closesocket(cfd); }
        }
        closesocket(srv);
        Sleep(1000);
    }

    WSACleanup();
    if (g_log) fclose(g_log);
    DeleteCriticalSection(&g_log_lock);
    if (mutex) CloseHandle(mutex);
    return 0;
}
