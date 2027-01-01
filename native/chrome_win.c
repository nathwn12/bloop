#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <stdint.h>
#include <wchar.h>
#include "version.h"

// Full-window native Windows 10/11 chrome for Bloop. Replaces the generic
// Win32 caption with the Blood-drawn top bar while keeping OS resize borders,
// Aero Snap, rounded corners, shadow, and native drag/double-click hit-testing.

#define BLOOP_CENTERED_PROP L"Bloop.NativeChrome.Centered"
#define BLOOP_BORDER RGB(70, 52, 59)

typedef struct {
    HWND hwnd;
    POINT origin;
    int cw, ch, dpi, zoomed;
} bloop_geo;
static bloop_geo g_geos[2];
static HWND g_main_hwnd;
static volatile int g_moving;

int bloop_is_moving(void) { return g_moving; }

static int win11_or_newer(void) {
    typedef void (WINAPI *RtlGetVersion_t)(PRTL_OSVERSIONINFOW);
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    RtlGetVersion_t fn = ntdll ? (RtlGetVersion_t)GetProcAddress(ntdll, "RtlGetVersion") : NULL;
    RTL_OSVERSIONINFOW info;
    memset(&info, 0, sizeof(info));
    info.dwOSVersionInfoSize = sizeof(info);
    if (fn) { fn(&info); return info.dwMajorVersion > 10 ||
        (info.dwMajorVersion == 10 && info.dwBuildNumber >= 22000); }
    return 1;
}

static int in_version_pill(int px, int py, int dpi) {
    int l = MulDiv(96, dpi, 96), r = MulDiv(166, dpi, 96);
    int t = MulDiv(6, dpi, 96), b = MulDiv(30, dpi, 96);
    return px >= l && px < r && py >= t && py < b;
}

static bloop_geo *geo_for(HWND w, int create) {
    for (int i = 0; i < 2; ++i)
        if (g_geos[i].hwnd == w) return &g_geos[i];
    if (!create) return NULL;
    for (int i = 0; i < 2; ++i)
        if (!g_geos[i].hwnd) { g_geos[i].hwnd = w; g_geos[i].dpi = 0; return &g_geos[i]; }
    return NULL;
}

static void refresh_geo(HWND w) {
    bloop_geo *g = geo_for(w, 1);
    if (!g) return;
    RECT cr;
    POINT o = {0, 0};
    if (!GetClientRect(w, &cr) || !ClientToScreen(w, &o)) return;
    g->origin = o;
    g->cw = cr.right - cr.left;
    g->ch = cr.bottom - cr.top;
    g->dpi = GetDpiForWindow(w);
    g->zoomed = IsZoomed(w);
}

static int scaled(HWND w, int n) { return MulDiv(n, GetDpiForWindow(w), 96); }

static void center_geometry(RECT work, RECT anchor, RECT *box) {
    LONG width = min(box->right - box->left, work.right - work.left);
    LONG height = min(box->bottom - box->top, work.bottom - work.top);
    LONG x = max(work.left, min(work.right - width, anchor.left + (anchor.right - anchor.left - width) / 2));
    LONG y = max(work.top, min(work.bottom - height, anchor.top + (anchor.bottom - anchor.top - height) / 2));
    *box = (RECT){x, y, x + width, y + height};
}

static void center_window(HWND w) {
    POINT mouse = {0};
    GetCursorPos(&mouse);
    MONITORINFO info = {0};
    info.cbSize = sizeof(info);
    RECT box;
    if (!GetMonitorInfoW(MonitorFromPoint(mouse, MONITOR_DEFAULTTONEAREST), &info) ||
        !GetWindowRect(w, &box)) return;
    RECT anchor = info.rcWork;
    for (int pass = 0; pass < 2; ++pass) {
        center_geometry(info.rcWork, anchor, &box);
        SetWindowPos(w, NULL, box.left, box.top, box.right - box.left, box.bottom - box.top,
                     SWP_NOACTIVATE | SWP_NOZORDER);
        if (!GetWindowRect(w, &box)) break;
    }
}

static LRESULT CALLBACK caption_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp,
                                     UINT_PTR id, DWORD_PTR bounds) {
    if (msg == WM_WINDOWPOSCHANGED || msg == WM_SIZE || msg == WM_DPICHANGED)
        refresh_geo(w);
    if (msg == WM_ENTERSIZEMOVE) { g_moving = 1; return DefSubclassProc(w, msg, wp, lp); }
    if (msg == WM_EXITSIZEMOVE) { g_moving = 0; return DefSubclassProc(w, msg, wp, lp); }
    if (msg == WM_NCHITTEST) {
        bloop_geo *g = geo_for(w, 0);
        if (g && g->dpi > 0) {
            int px = GET_X_LPARAM(lp) - g->origin.x;
            int py = GET_Y_LPARAM(lp) - g->origin.y;
            int height = (LOWORD(bounds) * g->dpi + 48) / 96;
            int buttons = (HIWORD(bounds) * g->dpi + 48) / 96;
            int grip = (5 * g->dpi + 48) / 96;
            int left = px < grip, right = px >= g->cw - grip;
            if (!g->zoomed) {
                if (py < grip) return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
                if (py >= g->ch - grip) return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
                if (left) return HTLEFT;
                if (right) return HTRIGHT;
            }
            if (py >= 0 && py < height && px >= 0 && px < g->cw - buttons)
                return in_version_pill(px, py, g->dpi) ? HTCLIENT : HTCAPTION;
        }
    }
    if (msg == WM_NCCALCSIZE && wp) {
        if (IsZoomed(w)) {
            MONITORINFO mon = {0};
            mon.cbSize = sizeof(mon);
            if (GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mon))
                ((NCCALCSIZE_PARAMS *)lp)->rgrc[0] = mon.rcWork;
        }
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        bloop_geo *g = geo_for(w, 0);
        if (g) g->hwnd = NULL;
        if (w == g_main_hwnd) g_main_hwnd = NULL;
        RemovePropW(w, BLOOP_CENTERED_PROP);
        RemoveWindowSubclass(w, caption_proc, id);
    }
    LRESULT hit = DefSubclassProc(w, msg, wp, lp);
    if (msg != WM_NCHITTEST || hit != HTCLIENT) return hit;
    POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    RECT client;
    if (!ScreenToClient(w, &pt) || !GetClientRect(w, &client)) return hit;
    int height = MulDiv(LOWORD(bounds), GetDpiForWindow(w), 96);
    int buttons = MulDiv(HIWORD(bounds), GetDpiForWindow(w), 96);
    if (!IsZoomed(w)) {
        int grip = scaled(w, 5);
        int left = pt.x < grip, right = pt.x >= client.right - grip;
        if (pt.y < grip) return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
        if (pt.y >= client.bottom - grip) return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
        if (left) return HTLEFT;
        if (right) return HTRIGHT;
    }
    if (pt.y < height && pt.x < client.right - buttons)
        return in_version_pill(pt.x, pt.y, GetDpiForWindow(w)) ? HTCLIENT : HTCAPTION;
    return hit;
}

uint64_t bloop_window(void) {
    HWND w = NULL;
    while ((w = FindWindowExW(NULL, w, L"BloodUiWindowClass", BLOOP_TITLE))) {
        if (GetWindowThreadProcessId(w, NULL) == GetCurrentThreadId())
            return (uintptr_t)w;
    }
    return 0;
}

int bloop_caption_no_center(uint64_t hwnd, int height, int buttons, int menus) {
    HWND w = (HWND)(uintptr_t)hwnd;
    if (!w || !IsWindow(w)) return 0;
    if (menus) g_main_hwnd = w;
    DWORD color = BLOOP_BORDER;
    DwmSetWindowAttribute(w, 34, &color, sizeof(color));
    if (!SetWindowSubclass(w, caption_proc, 1,
                           (DWORD_PTR)MAKELONG(height, buttons) | ((DWORD_PTR)menus << 32)))
        return 0;
    refresh_geo(w);
    return 1;
}

int bloop_caption(uint64_t hwnd, int height, int buttons, int menus) {
    HWND w = (HWND)(uintptr_t)hwnd;
    if (bloop_caption_no_center(hwnd, height, buttons, menus) == 0) return 0;
    if (!GetPropW(w, BLOOP_CENTERED_PROP)) {
        center_window(w);
        SetPropW(w, BLOOP_CENTERED_PROP, (HANDLE)1);
    }
    return 1;
}

int bloop_chrome(uint64_t hwnd) {
    HWND w = (HWND)(uintptr_t)hwnd;
    if (!w || !IsWindow(w)) return 0;
    LONG_PTR style = GetWindowLongPtrW(w, GWL_STYLE);
    if (!style) return 0;
    LONG_PTR frameless = (style & ~WS_CAPTION) | WS_THICKFRAME | WS_SYSMENU |
                         WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    SetWindowLongPtrW(w, GWL_STYLE, frameless);
    SetWindowPos(w, NULL, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    DWORD dark = 1;
    DwmSetWindowAttribute(w, 20, &dark, sizeof(dark));
    if (win11_or_newer()) {
        DWORD corner = 2; // DWMWCP_ROUND
        DWORD border = RGB(70, 52, 59);
        DWORD backdrop = 2; // DWMSBT_MAINWINDOW
        DwmSetWindowAttribute(w, 33, &corner, sizeof(corner));
        DwmSetWindowAttribute(w, 34, &border, sizeof(border));
        if (DwmSetWindowAttribute(w, 38, &backdrop, sizeof(backdrop)) != 0) {
            DWORD legacy_mica = 1;
            DwmSetWindowAttribute(w, 1029, &legacy_mica, sizeof(legacy_mica));
        }
    } else {
        // Windows 10 has no corner/backdrop attributes; extend the dark DWM
        // frame into the client edge so the frameless window keeps shadow/edge.
        MARGINS m = {1, 1, 1, 1};
        DwmExtendFrameIntoClientArea(w, &m);
    }
    HMODULE hinst = GetModuleHandleW(NULL);
    HICON big = (HICON)LoadImageW(hinst, MAKEINTRESOURCEW(101), IMAGE_ICON, 32, 32, 0);
    HICON small_icon = (HICON)LoadImageW(hinst, MAKEINTRESOURCEW(101), IMAGE_ICON, 16, 16, 0);
    if (big) SendMessageW(w, WM_SETICON, ICON_BIG, (LPARAM)big);
    if (small_icon) SendMessageW(w, WM_SETICON, ICON_SMALL, (LPARAM)small_icon);
    return 1;
}

int bloop_caption_button(uint64_t hwnd, int which) {
    HWND w = (HWND)(uintptr_t)hwnd;
    if (!w || !IsWindow(w)) return 0;
    UINT cmd = 0;
    if (which == 1) cmd = SC_MINIMIZE;
    else if (which == 2) cmd = IsZoomed(w) ? SC_RESTORE : SC_MAXIMIZE;
    else if (which == 3) cmd = SC_CLOSE;
    else return 0;
    return PostMessageW(w, WM_SYSCOMMAND, cmd, 0) != 0;
}
