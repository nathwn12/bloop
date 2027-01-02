#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <knownfolders.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <wctype.h>
#include <wchar.h>
#include "version.h"

static int utf8_to_wide(const char *s, wchar_t *out, int cap) {
    int r = MultiByteToWideChar(CP_UTF8, 0, s, -1, out, cap);
    return r > 0 ? 0 : -1;
}

static int wide_to_utf8(const wchar_t *s, char *out, size_t cap) {
    int need = WideCharToMultiByte(CP_UTF8, 0, s, -1, NULL, 0, NULL, NULL);
    if (need <= 0 || (size_t)need > cap) return -1;
    int wrote = WideCharToMultiByte(CP_UTF8, 0, s, -1, out, (int)cap, NULL, NULL);
    if (wrote <= 0) return -1;
    for (int i = 0; i < wrote - 1; i++) {
        if (out[i] == '\\') out[i] = '/';
    }
    return wrote - 1;
}

int bloop_sha256_file(const char *path, size_t path_len, char *out, size_t cap) {
    char pbuf[1024];
    if (path_len >= sizeof(pbuf) || cap < 65) return -1;
    memcpy(pbuf, path, path_len);
    pbuf[path_len] = 0;
    wchar_t wpath[1024];
    if (utf8_to_wide(pbuf, wpath, 1024) < 0) return -2;
    HANDLE hf = CreateFileW(wpath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) return -3;
    BCRYPT_ALG_HANDLE alg = NULL;
    BCRYPT_HASH_HANDLE hash = NULL;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0) { CloseHandle(hf); return -4; }
    if (BCryptCreateHash(alg, &hash, NULL, 0, NULL, 0, 0) < 0) { BCryptCloseAlgorithmProvider(alg, 0); CloseHandle(hf); return -5; }
    unsigned char buf[1 << 20];
    DWORD got = 0;
    int ok = 1;
    while (ReadFile(hf, buf, sizeof(buf), &got, NULL) && got > 0) {
        if (BCryptHashData(hash, buf, got, 0) < 0) { ok = 0; break; }
    }
    CloseHandle(hf);
    if (!ok) { BCryptDestroyHash(hash); BCryptCloseAlgorithmProvider(alg, 0); return -6; }
    unsigned char digest[32];
    if (BCryptFinishHash(hash, digest, sizeof(digest), 0) < 0) ok = 0;
    BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (!ok) return -7;
    static const char hexd[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        out[i * 2] = hexd[digest[i] >> 4];
        out[i * 2 + 1] = hexd[digest[i] & 15];
    }
    out[64] = 0;
    return 64;
}

int bloop_http_download(const char *url, size_t url_len, const char *dest, size_t dest_len) {
    char ubuf[2048];
    char dbuf[1024];
    if (url_len >= sizeof(ubuf) || dest_len >= sizeof(dbuf)) return -1;
    memcpy(ubuf, url, url_len);
    ubuf[url_len] = 0;
    memcpy(dbuf, dest, dest_len);
    dbuf[dest_len] = 0;
    wchar_t wurl[2048];
    wchar_t wdest[1024];
    if (utf8_to_wide(ubuf, wurl, 2048) < 0 || utf8_to_wide(dbuf, wdest, 1024) < 0) return -2;
    URL_COMPONENTSW parts = {0};
    parts.dwStructSize = sizeof(parts);
    wchar_t host[512] = {0};
    wchar_t path[2048] = {0};
    parts.lpszHostName = host;
    parts.dwHostNameLength = 512;
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(wurl, 0, 0, &parts)) return -3;
    HINTERNET hsession = WinHttpOpen(L"Bloop provisioning", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hsession) return -(int)GetLastError();
    WinHttpSetTimeouts(hsession, 30000, 30000, 30000, 300000);
    HINTERNET hconnect = WinHttpConnect(hsession, host, parts.nPort, 0);
    if (!hconnect) { WinHttpCloseHandle(hsession); return -(int)GetLastError(); }
    DWORD flags = (parts.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hrequest = WinHttpOpenRequest(hconnect, L"GET", path, NULL, WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hrequest) { WinHttpCloseHandle(hconnect); WinHttpCloseHandle(hsession); return -(int)GetLastError(); }
    DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hrequest, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy));
    if (!WinHttpSendRequest(hrequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(hrequest, NULL)) {
        int e = -(int)GetLastError();
        WinHttpCloseHandle(hrequest);
        WinHttpCloseHandle(hconnect);
        WinHttpCloseHandle(hsession);
        return e;
    }
    DWORD status = 0;
    DWORD status_len = sizeof(status);
    WinHttpQueryHeaders(hrequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_len, WINHTTP_NO_HEADER_INDEX);
    HANDLE hf = CreateFileW(wdest, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        WinHttpCloseHandle(hrequest);
        WinHttpCloseHandle(hconnect);
        WinHttpCloseHandle(hsession);
        return -1000 - (int)GetLastError();
    }
    unsigned char buf[1 << 16];
    DWORD avail = 0;
    int rc = 0;
    while (WinHttpQueryDataAvailable(hrequest, &avail) && avail > 0) {
        DWORD toread = avail < sizeof(buf) ? avail : (DWORD)sizeof(buf);
        DWORD readn = 0;
        if (!WinHttpReadData(hrequest, buf, toread, &readn) || readn == 0) break;
        DWORD wrote = 0;
        if (!WriteFile(hf, buf, readn, &wrote, NULL) || wrote != readn) { rc = -2000; break; }
    }
    CloseHandle(hf);
    WinHttpCloseHandle(hrequest);
    WinHttpCloseHandle(hconnect);
    WinHttpCloseHandle(hsession);
    if (rc != 0) return rc;
    if (status < 200 || status >= 300) return -3000 - (int)status;
    return 0;
}

int bloop_wall_stamp(char *out, size_t cap) {
    if (cap < 32) return -1;
    SYSTEMTIME st;
    GetLocalTime(&st);
    int n = snprintf(out, cap, "%04d-%02d-%02d %02d-%02d-%02d",
                     st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return n > 0 ? n : -1;
}

static int writable_folder(const wchar_t *path) {
    if (!((iswalpha(path[0]) && path[1] == L':' && (path[2] == L'/' || path[2] == L'\\')) ||
          (path[0] == L'\\' && path[1] == L'\\') || (path[0] == L'/' && path[1] == L'/'))) return 0;
    DWORD attrs = GetFileAttributesW(path);
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY)) return 0;
    HANDLE dir = CreateFileW(path, FILE_ADD_FILE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (dir == INVALID_HANDLE_VALUE) return 0;
    CloseHandle(dir);
    return 1;
}

static int decode_path(const char *path, size_t len, wchar_t *out) {
    if (!len || len >= 1024 || memchr(path, 0, len)) return 0;
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, (int)len, out, 1023);
    out[n] = 0;
    return n;
}

int bloop_folder_ready(const char *path, size_t len) {
    wchar_t dir[1024];
    return decode_path(path, len, dir) && writable_folder(dir);
}

int bloop_default_folder(char *out, size_t cap) {
    const KNOWNFOLDERID *folders[] = {&FOLDERID_Desktop, &FOLDERID_Downloads};
    for (int i = 0; i < 2; ++i) {
        PWSTR path = NULL;
        int n = -1;
        if (SUCCEEDED(SHGetKnownFolderPath(folders[i], 0, NULL, &path)) && path && writable_folder(path))
            n = wide_to_utf8(path, out, cap);
        CoTaskMemFree(path);
        if (n > 0) return n;
    }
    return -1;
}

int bloop_store_settings(const char *path, size_t len, const char *data, size_t size) {
    wchar_t dest[1024], tmp[1060];
    if (!decode_path(path, len, dest) || !size || size > MAXDWORD) return 0;
    swprintf(tmp, 1060, L"%ls.%lu.tmp", dest, GetCurrentProcessId());
    HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    DWORD written = 0;
    BOOL ok = WriteFile(f, data, (DWORD)size, &written, NULL) && written == size && FlushFileBuffers(f);
    if (!CloseHandle(f) || !ok || !MoveFileExW(tmp, dest, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp);
        return 0;
    }
    return 1;
}

int bloop_autostart_set(int on) {
    wchar_t exe[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return -1;
    wchar_t value[MAX_PATH + 10];
    value[0] = L'"';
    memcpy(value + 1, exe, n * sizeof(wchar_t));
    value[1 + n] = L'"';
    lstrcpyW(value + 2 + n, L" --tray");
    HKEY key = NULL;
    LONG r = RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &key);
    if (r != ERROR_SUCCESS) return -(int)r;
    if (on) {
        r = RegSetValueExW(key, L"Bloop", 0, REG_SZ, (const BYTE *)value, (DWORD)((lstrlenW(value) + 1) * sizeof(wchar_t)));
    } else {
        r = RegDeleteValueW(key, L"Bloop");
        if (r == ERROR_FILE_NOT_FOUND) r = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    return r == ERROR_SUCCESS ? 0 : -(int)r;
}

int bloop_autostart_get(void) {
    HKEY key = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return 0;
    wchar_t buf[2048];
    DWORD size = sizeof(buf);
    DWORD type = 0;
    LONG r = RegQueryValueExW(key, L"Bloop", NULL, &type, (LPBYTE)buf, &size);
    RegCloseKey(key);
    if (r != ERROR_SUCCESS || type != REG_SZ || size < sizeof(wchar_t)) return 0;
    size_t count = size / sizeof(wchar_t);
    buf[count - 1] = 0;
    wchar_t exe[MAX_PATH], legacy[MAX_PATH + 2], tray[MAX_PATH + 10];
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (!n || n >= MAX_PATH) return 0;
    wsprintfW(legacy, L"\"%s\"", exe);
    wsprintfW(tray, L"\"%s\" --tray", exe);
    if (!_wcsicmp(buf, tray)) return 1;
    if (!_wcsicmp(buf, legacy)) return bloop_autostart_set(1) == 0 ? 1 : 0;
    return 0;
}

static HANDLE open_request;

int bloop_open_requested(void) {
    return open_request && WaitForSingleObject(open_request, 0) == WAIT_OBJECT_0;
}

int bloop_single_instance(int startup) {
    wchar_t env[16];
    if (GetEnvironmentVariableW(L"BLOOP_ALLOW_MULTI", env, 16) > 0 &&
        env[0] != L'0' && env[0] != 0) {
        return 1;
    }
    open_request = CreateEventW(NULL, FALSE, FALSE, L"BloopOpenRequest");
    HANDLE m = CreateMutexW(NULL, TRUE, L"BloopSingleInstance");
    if (!m) return 0;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (!startup && open_request) SetEvent(open_request);
        CloseHandle(m);
        return 0;
    }
    return 1;
}

int bloop_ui_show(void) {
    HWND w = FindWindowW(NULL, BLOOP_TITLE);
    if (!w) w = FindWindowW(L"BloodUiWindowClass", NULL);
    if (!w) return 0;
    ShowWindow(w, IsIconic(w) ? SW_RESTORE : SW_SHOW);
    BringWindowToTop(w);
    SetForegroundWindow(w);
    return 1;
}

long long bloop_ram_total_mib(void) {
    MEMORYSTATUSEX m;
    memset(&m, 0, sizeof(m));
    m.dwLength = sizeof(m);
    if (!GlobalMemoryStatusEx(&m)) return 0;
    return (long long)(m.ullTotalPhys / 1048576ULL);
}

long long bloop_ram_avail_mib(void) {
    MEMORYSTATUSEX m;
    memset(&m, 0, sizeof(m));
    m.dwLength = sizeof(m);
    if (!GlobalMemoryStatusEx(&m)) return 0;
    return (long long)(m.ullAvailPhys / 1048576ULL);
}
