/*
 * nt-url-open.exe — Windows -> Linux default browser bridge over VirtIO AF_VSOCK.
 *
 * Registered as a standard Windows browser handler (NTSeamlessBrowser / NTSeamlessURL)
 * for http://, https://, and mailto: links. Forwards URLs to the Linux host's
 * nt-rail-client portal listener on AF_VSOCK (CID=2, port=5680) with zero console
 * flash and zero virtual NIC requirement (works even in --no-net VMs).
 *
 * Build (Linux cross-compile):
 *   x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -municode -mwindows -o nt-url-open.exe nt_url_open.c -lws2_32 -lshell32
 */
#define _WIN32_WINNT 0x0A00
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>

#define VMADDR_CID_HOST      2u
#define NT_PORTAL_VSOCK_PORT 5680u
#define MAX_URL_BYTES        4096

typedef struct {
    ADDRESS_FAMILY svm_family;
    USHORT         svm_reserved1;
    UINT           svm_port;
    UINT           svm_cid;
} SOCKADDR_VM;

static int has_prefix_ci(const char *s, const char *prefix) {
    while (*prefix) {
        if (!*s || tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) return 0;
        s++;
        prefix++;
    }
    return 1;
}

static int validate_url_utf8(const char *url) {
    if (!url || !url[0]) return 0;
    size_t len = strlen(url);
    if (len == 0 || len > MAX_URL_BYTES) return 0;
    if (!has_prefix_ci(url, "http://") &&
        !has_prefix_ci(url, "https://") &&
        !has_prefix_ci(url, "mailto:")) {
        return 0;
    }
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)url[i];
        if (c < 0x20 || c == 0x7F) return 0;
    }
    return 1;
}

static SOCKET connect_vsock_host(uint32_t port) {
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
            DWORD to_ms = 2500;
            setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&to_ms, sizeof(to_ms));
            setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&to_ms, sizeof(to_ms));
            SOCKADDR_VM addr;
            ZeroMemory(&addr, sizeof(addr));
            addr.svm_family = (ADDRESS_FAMILY)protos[i].iAddressFamily;
            addr.svm_cid    = VMADDR_CID_HOST;
            addr.svm_port   = (UINT)port;
            if (connect(s, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
                break;
            }
            closesocket(s);
            s = INVALID_SOCKET;
        }
    }
    free(protos);
    return s;
}

static int send_all(SOCKET s, const char *buf, int len) {
    int off = 0;
    int retries = 0;
    while (off < len) {
        int n = send(s, buf + off, len - off, 0);
        if (n <= 0) {
            int err = WSAGetLastError();
            if ((err == WSAEINTR || err == WSAEWOULDBLOCK || err == WSAENOBUFS ||
                 (unsigned int)err == 0xC0000023u) && retries < 1000) {
                retries++;
                Sleep(1);
                continue;
            }
            return -1;
        }
        retries = 0;
        off += n;
    }
    return 0;
}

static int read_user_choice_progid_root(HKEY hRoot, const wchar_t *prefix, const wchar_t *scheme,
                                        wchar_t *out, DWORD out_chars) {
    wchar_t paths[2][384];
    if (prefix && prefix[0]) {
        _snwprintf(paths[0], 384,
            L"%ls\\Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\%ls\\UserChoiceLatest\\ProgId",
            prefix, scheme);
        _snwprintf(paths[1], 384,
            L"%ls\\Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\%ls\\UserChoice",
            prefix, scheme);
    } else {
        _snwprintf(paths[0], 384,
            L"Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\%ls\\UserChoiceLatest\\ProgId",
            scheme);
        _snwprintf(paths[1], 384,
            L"Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\%ls\\UserChoice",
            scheme);
    }
    paths[0][383] = L'\0';
    paths[1][383] = L'\0';

    for (int i = 0; i < 2; i++) {
        HKEY hKey = NULL;
        if (RegOpenKeyExW(hRoot, paths[i], 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
            DWORD type = 0;
            DWORD cb = out_chars * (DWORD)sizeof(wchar_t);
            LONG rc = RegQueryValueExW(hKey, L"ProgId", NULL, &type, (LPBYTE)out, &cb);
            RegCloseKey(hKey);
            if (rc == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && out[0] != L'\0') {
                out[out_chars - 1] = L'\0';
                return 1;
            }
        }
    }
    return 0;
}

static int read_user_choice_progid(const wchar_t *scheme, wchar_t *out, DWORD out_chars) {
    return read_user_choice_progid_root(HKEY_CURRENT_USER, NULL, scheme, out, out_chars);
}

static void write_status_json(void) {
    int registered = 0;
    HKEY hReg = NULL;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\RegisteredApplications", 0, KEY_READ, &hReg) == ERROR_SUCCESS) {
        wchar_t val[256] = {0};
        DWORD cb = sizeof(val), type = 0;
        if (RegQueryValueExW(hReg, L"NTSeamlessBrowser", NULL, &type, (LPBYTE)val, &cb) == ERROR_SUCCESS && val[0]) {
            registered = 1;
        }
        RegCloseKey(hReg);
    }

    wchar_t w_http[128] = {0}, w_https[128] = {0};
    for (DWORD idx = 0; ; idx++) {
        wchar_t sid[128] = {0};
        DWORD sid_len = 128;
        LONG rc = RegEnumKeyExW(HKEY_USERS, idx, sid, &sid_len, NULL, NULL, NULL, NULL);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc != ERROR_SUCCESS) continue;
        if (wcsncmp(sid, L"S-1-5-21-", 9) != 0) continue;
        if (wcsstr(sid, L"_Classes") != NULL) continue;
        wchar_t tmp[128] = {0};
        if (read_user_choice_progid_root(HKEY_USERS, sid, L"http", tmp, 128)) wcscpy(w_http, tmp);
        tmp[0] = L'\0';
        if (read_user_choice_progid_root(HKEY_USERS, sid, L"https", tmp, 128)) wcscpy(w_https, tmp);
    }

    char http_u8[256] = "", https_u8[256] = "";
    WideCharToMultiByte(CP_UTF8, 0, w_http, -1, http_u8, (int)sizeof(http_u8), NULL, NULL);
    WideCharToMultiByte(CP_UTF8, 0, w_https, -1, https_u8, (int)sizeof(https_u8), NULL, NULL);
    for (char *p = http_u8; *p; p++) if (*p == '"' || *p == '\\') *p = '_';
    for (char *p = https_u8; *p; p++) if (*p == '"' || *p == '\\') *p = '_';

    char out[768];
    int n = snprintf(out, sizeof(out),
        "{\"registered\":%s,\"exe_present\":true,\"http_progid\":\"%s\",\"https_progid\":\"%s\"}\n",
        registered ? "true" : "false", http_u8, https_u8);
    if (n > 0) {
        HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
        if (hOut && hOut != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            WriteFile(hOut, out, (DWORD)n, &written, NULL);
        }
    }
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR lpCmdLine, int nShow) {
    (void)hInst; (void)hPrev; (void)lpCmdLine; (void)nShow;
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv || argc < 2) {
        if (argv) LocalFree(argv);
        return 1;
    }

    for (int i = 1; i < argc; i++) {
        if (wcscmp(argv[i], L"--status") == 0) {
            LocalFree(argv);
            write_status_json();
            return 0;
        }
        if (wcscmp(argv[i], L"--open-default-settings") == 0) {
            LocalFree(argv);
            HINSTANCE res = ShellExecuteW(
                NULL, L"open",
                L"ms-settings:defaultapps?registeredAppMachine=NTSeamlessBrowser",
                NULL, NULL, SW_SHOWNORMAL);
            return ((INT_PTR)res > 32) ? 0 : 6;
        }
        if (wcscmp(argv[i], L"--check-default") == 0) {
            LocalFree(argv);
            wchar_t http_id[128] = {0}, https_id[128] = {0};
            int ok_http = read_user_choice_progid(L"http", http_id, 128) &&
                          _wcsicmp(http_id, L"NTSeamlessURL") == 0;
            int ok_https = read_user_choice_progid(L"https", https_id, 128) &&
                           _wcsicmp(https_id, L"NTSeamlessURL") == 0;
            return (ok_http && ok_https) ? 0 : 1;
        }
    }

    const wchar_t *wurl = NULL;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == L'-') continue;
        wurl = argv[i];
        break;
    }
    if (!wurl) {
        LocalFree(argv);
        return 1;
    }

    char url_utf8[MAX_URL_BYTES + 16];
    int n = WideCharToMultiByte(CP_UTF8, 0, wurl, -1, url_utf8, (int)sizeof(url_utf8), NULL, NULL);
    LocalFree(argv);
    if (n <= 1 || !validate_url_utf8(url_utf8)) {
        return 2;
    }

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 3;

    SOCKET s = connect_vsock_host(NT_PORTAL_VSOCK_PORT);
    if (s == INVALID_SOCKET) {
        WSACleanup();
        return 4;
    }

    char payload[MAX_URL_BYTES + 32];
    int plen = snprintf(payload, sizeof(payload), "OPEN_URL\t%s\n", url_utf8);
    int ok = 0;
    if (plen > 0 && plen < (int)sizeof(payload) && send_all(s, payload, plen) == 0) {
        char resp[32] = {0};
        int r = recv(s, resp, (int)sizeof(resp) - 1, 0);
        if (r >= 2 && strncmp(resp, "OK", 2) == 0) ok = 1;
    }

    closesocket(s);
    WSACleanup();
    return ok ? 0 : 5;
}
