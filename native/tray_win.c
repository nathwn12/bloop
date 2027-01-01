#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <string.h>
#include <stdlib.h>
#include "panels.h"
#include "version.h"

#define WM_BIND (WM_APP + 2)
#define WM_TRAYICON (WM_APP + 1)
#define HOTKEY_ID_BASE 0xB001
#define IDM_OPEN 1001
#define IDM_SHOT 1003
#define IDM_REC 1004
#define IDM_REPLAY 1005
#define IDM_QUIT 1002

#define ACT_NONE 0
#define ACT_OPEN 1
#define ACT_SHOT 2
#define ACT_REC 3
#define ACT_REPLAY 4
#define ACT_QUIT 5

static volatile LONG g_hotkey_count[3] = {0, 0, 0};
static volatile LONG g_pending_action = 0;
static volatile LONG g_last_error = 0;
static volatile LONG g_started = 0;
static HWND g_hwnd = NULL;
static DWORD g_thread_id = 0;
static HANDLE g_thread = NULL;
static HICON g_icon = NULL;

static volatile LONG g_cap_state, g_cap_mods, g_cap_vk;
static int bind_slot(HWND hwnd, int slot, int mods, int vk);
static volatile LONG g_has_tray;
static UINT g_bound[3], g_binding[3];

static void set_err(void) {
    LONG e = (LONG)GetLastError();
    if (e != 0) InterlockedExchange(&g_last_error, e);
}

static HICON make_icon(void) {
    const int S = 32;
    HDC screen = GetDC(NULL);
    HDC dc = CreateCompatibleDC(screen);
    HBITMAP color = CreateCompatibleBitmap(screen, S, S);
    HBITMAP mask = CreateCompatibleBitmap(screen, S, S);
    ReleaseDC(NULL, screen);
    if (!dc || !color || !mask) {
        if (dc) DeleteDC(dc);
        if (color) DeleteObject(color);
        if (mask) DeleteObject(mask);
        return NULL;
    }
    RECT rc = {0, 0, S, S};
    HGDIOBJ oc = SelectObject(dc, color);
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(0x46, 0x34, 0x3B));
    HBRUSH bg = CreateSolidBrush(RGB(0x0E, 0x0A, 0x0B));
    HBRUSH fg = CreateSolidBrush(RGB(0xF9, 0x72, 0x6E));
    FillRect(dc, &rc, bg);
    SelectObject(dc, fg);
    SelectObject(dc, pen);
    Ellipse(dc, 8, 8, 24, 24);
    SelectObject(dc, bg);
    Ellipse(dc, 13, 13, 19, 19);
    SelectObject(dc, oc);
    DeleteObject(pen);
    DeleteObject(bg);
    DeleteObject(fg);
    DeleteDC(dc);

    HDC dc2 = CreateCompatibleDC(NULL);
    HGDIOBJ om = SelectObject(dc2, mask);
    HBRUSH black = CreateSolidBrush(RGB(0, 0, 0));
    FillRect(dc2, &rc, black);
    SelectObject(dc2, om);
    DeleteObject(black);
    DeleteDC(dc2);

    ICONINFO ii = {0};
    ii.fIcon = TRUE;
    ii.hbmColor = color;
    ii.hbmMask = mask;
    HICON h = CreateIconIndirect(&ii);
    DeleteObject(color);
    DeleteObject(mask);
    return h;
}

static volatile LONG dark_theme = 1;
static UINT taskbar_created, menu_dpi;
static HFONT menu_font;
static BOOL menu_dark;
static const struct { UINT id; const wchar_t *label; } items[] = {
    {IDM_OPEN, L"&Open Bloop"}, {0, NULL}, {IDM_SHOT, L"&Screenshot"},
    {IDM_REC, L"&Record / Stop"}, {IDM_REPLAY, L"&Clip"}, {0, NULL}, {IDM_QUIT, L"&Quit"}
};

static void add_icon(void) {
    NOTIFYICONDATAW nid = {0};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_TRAYICON;
    nid.hIcon = g_icon;
    lstrcpynW(nid.szTip, L"Bloop", 128);
    InterlockedExchange(&g_has_tray, Shell_NotifyIconW(NIM_ADD, &nid));
    if (!g_has_tray) set_err();
}

int bloop_menu_theme(int dark) {
    return InterlockedExchange(&dark_theme, dark);
}

static int px(int value) { return MulDiv(value, menu_dpi, 96); }

static COLORREF menu_bg(BOOL active) {
    if (active) return menu_dark ? RGB(249,114,110) : RGB(168,30,58);
    return menu_dark ? RGB(46,34,38) : RGB(243,227,224);
}

static void draw_item(DRAWITEMSTRUCT *d) {
    BOOL active = !!(d->itemState & ODS_SELECTED);
    RECT r = d->rcItem;
    HDC dc = d->hDC;
    int saved = SaveDC(dc);
    SetDCBrushColor(dc, menu_bg(active));
    FillRect(dc, &r, GetStockObject(DC_BRUSH));
    r.left += px(14);
    r.right -= px(14);
    if (!d->itemData) {
        r.top = (r.top + r.bottom) / 2;
        r.bottom = r.top + px(1);
        SetDCBrushColor(dc, menu_dark ? RGB(105,58,67) : RGB(201,173,168));
        FillRect(dc, &r, GetStockObject(DC_BRUSH));
    } else {
        SelectObject(dc, menu_font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, menu_dark != active ? RGB(243,227,224) : RGB(34,22,25));
        DrawTextW(dc, (LPCWSTR)d->itemData, -1, &r, DT_VCENTER | DT_SINGLELINE |
                  ((d->itemState & ODS_NOACCEL) ? DT_HIDEPREFIX : 0));
    }
    RestoreDC(dc, saved);
}

static void show_context_menu(HWND hwnd) {
    POINT pt = {0, 0};
    GetCursorPos(&pt);
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    SetWindowPos(hwnd, NULL, pt.x, pt.y, 1, 1, SWP_NOACTIVATE | SWP_NOZORDER);
    menu_dpi = GetDpiForWindow(hwnd);
    if (!menu_dpi) menu_dpi = 96;
    menu_dark = InterlockedCompareExchange(&dark_theme, 0, 0) != 0;
    NONCLIENTMETRICSW metrics = {sizeof(metrics)};
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, menu_dpi))
        menu_font = CreateFontIndirectW(&metrics.lfMenuFont);
    HIGHCONTRASTW hc = {sizeof(hc)};
    BOOL custom = menu_font && !(SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0)
                                && (hc.dwFlags & HCF_HIGHCONTRASTON));
    HBRUSH bg = custom ? CreateSolidBrush(menu_bg(FALSE)) : NULL;
    if (bg) {
        MENUINFO info = {sizeof(info), MIM_BACKGROUND};
        info.hbrBack = bg;
        SetMenuInfo(menu, &info);
    }
    for (UINT i = 0; i < ARRAYSIZE(items); i++) {
        UINT flags = items[i].id ? MF_STRING : MF_SEPARATOR;
        AppendMenuW(menu, flags | (custom ? MF_OWNERDRAW : 0), items[i].id, items[i].label);
    }
    SetForegroundWindow(hwnd);
    UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
    if (bg) DeleteObject(bg);
    if (menu_font) DeleteObject(menu_font);
    menu_font = NULL;
    switch (cmd) {
    case IDM_OPEN: InterlockedExchange(&g_pending_action, ACT_OPEN); break;
    case IDM_SHOT: InterlockedExchange(&g_pending_action, ACT_SHOT); break;
    case IDM_REC: InterlockedExchange(&g_pending_action, ACT_REC); break;
    case IDM_REPLAY: InterlockedExchange(&g_pending_action, ACT_REPLAY); break;
    case IDM_QUIT: InterlockedExchange(&g_pending_action, ACT_QUIT); break;
    default: break;
    }
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (taskbar_created && msg == taskbar_created) {
        add_icon();
        return 0;
    }
    switch (msg) {
    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT *m = (MEASUREITEMSTRUCT *)lparam;
        if (m->CtlType != ODT_MENU) break;
        m->itemWidth = px(172);
        m->itemHeight = px(m->itemData ? 34 : 9);
        return TRUE;
    }
    case WM_DRAWITEM:
        if (((DRAWITEMSTRUCT *)lparam)->CtlType != ODT_MENU) break;
        draw_item((DRAWITEMSTRUCT *)lparam);
        return TRUE;
    case WM_MENUCHAR:
        for (UINT i = 0; i < ARRAYSIZE(items); i++)
            if (items[i].label && LOWORD(wparam) == items[i].label[1] + 32)
                return MAKELRESULT(i, MNC_EXECUTE);
        return MAKELRESULT(0, MNC_IGNORE);
    case WM_BIND:
        return bind_slot(hwnd, (int)wparam, LOWORD(lparam), HIWORD(lparam));
    case WM_HOTKEY: {
        int slot = ((int)wparam - HOTKEY_ID_BASE) % 3;
        if (slot < 0 || slot >= 3 || !g_bound[slot] || g_bound[slot] != wparam) return 0;
        // An existing global shortcut can consume keydown before the UI receives it.
        if (InterlockedCompareExchange(&g_cap_state, 0, 0) == 1) {
            InterlockedExchange(&g_cap_mods, LOWORD(g_binding[slot]));
            InterlockedExchange(&g_cap_vk, HIWORD(g_binding[slot]));
            InterlockedCompareExchange(&g_cap_state, 2, 1);
        } else if (!InterlockedCompareExchange(&g_cap_state, 0, 0)) {
            InterlockedIncrement(&g_hotkey_count[slot]);
        }
        return 0;
    }
    case WM_TRAYICON:
        if (lparam == WM_RBUTTONUP || lparam == WM_CONTEXTMENU) {
            show_context_menu(hwnd);
        } else if (lparam == WM_LBUTTONUP || lparam == WM_LBUTTONDBLCLK) {
            InterlockedExchange(&g_pending_action, ACT_OPEN);
        }
        return 0;
    case WM_CLOSE:
        {
            NOTIFYICONDATAW nid = {0};
            nid.cbSize = sizeof(nid);
            nid.hWnd = hwnd;
            nid.uID = 1;
            Shell_NotifyIconW(NIM_DELETE, &nid);
        }
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        InterlockedExchange(&g_has_tray, 0);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

static DWORD WINAPI helper_thread(LPVOID param) {
    HINSTANCE hinst = (HINSTANCE)param;
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hinst;
    wc.lpszClassName = L"BloopTrayHelper";
    if (!RegisterClassW(&wc)) {
        set_err();
        return 1;
    }
    // Message-only windows miss Explorer's TaskbarCreated broadcast.
    taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    g_hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"Bloop tray helper", WS_POPUP, 0, 0, 0, 0, NULL,
                             NULL, hinst, NULL);
    if (!g_hwnd) {
        set_err();
        return 2;
    }
    g_icon = (HICON)LoadImageW(hinst, MAKEINTRESOURCEW(101), IMAGE_ICON, 32, 32, 0);
    if (!g_icon) g_icon = make_icon();
    if (!g_icon) g_icon = LoadIconW(NULL, IDI_APPLICATION);

    add_icon();

    InterlockedExchange(&g_started, 1);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    for (int i = 0; i < 3; i++) if (g_bound[i]) UnregisterHotKey(g_hwnd, g_bound[i]);
    {
        NOTIFYICONDATAW dnid = {0};
        dnid.cbSize = sizeof(dnid);
        dnid.hWnd = g_hwnd;
        dnid.uID = 1;
        Shell_NotifyIconW(NIM_DELETE, &dnid);
    }
    if (g_hwnd) {
        DestroyWindow(g_hwnd);
        g_hwnd = NULL;
    }
    return 0;
}

int bloop_helper_start(void) {
    if (g_thread) return 0;
    HMODULE h = GetModuleHandleW(NULL);
    g_thread = CreateThread(NULL, 0, helper_thread, (LPVOID)h, 0, &g_thread_id);
    if (!g_thread) {
        set_err();
        return -1;
    }
    for (int i = 0; i < 200; i++) {
        if (InterlockedCompareExchange(&g_started, 1, 1) == 1) break;
        if (InterlockedCompareExchange(&g_last_error, 0, 0) != 0 && g_thread_id != 0) {
            DWORD wc = 0;
            if (GetExitCodeThread(g_thread, &wc) && wc != STILL_ACTIVE) break;
        }
        Sleep(10);
    }
    return InterlockedCompareExchange(&g_started, 1, 1) == 1 ? (g_has_tray ? 0 : -3) : -2;
}

int bloop_helper_stop(void) {
    if (!g_thread) return 0;
    PostThreadMessageW(g_thread_id, WM_QUIT, 0, 0);
    DWORD r = WaitForSingleObject(g_thread, 3000);
    CloseHandle(g_thread);
    g_thread = NULL;
    g_hwnd = NULL;
    InterlockedExchange(&g_started, 0);
    if (g_icon) {
        DestroyIcon(g_icon);
        g_icon = NULL;
    }
    return r == WAIT_OBJECT_0 ? 0 : -3;
}

int bloop_helper_last_error(void) {
    return (int)InterlockedCompareExchange(&g_last_error, 0, 0);
}

int bloop_helper_running(void) {
    return (int)InterlockedCompareExchange(&g_started, 1, 1);
}

static HWND capture_window;
static BOOL CALLBACK find_app(HWND hwnd, LPARAM unused);
extern int bloop_open_requested(void);

int bloop_tray_action(void) {
    static HWND decorated;
    if (!decorated && g_icon) {
        EnumWindows(find_app, 0);
        if (capture_window) {
            decorated = capture_window;
            SendMessageW(decorated, WM_SETICON, ICON_BIG, (LPARAM)g_icon);
            SendMessageW(decorated, WM_SETICON, ICON_SMALL, (LPARAM)g_icon);
        }
    }
    int action = (int)InterlockedExchange(&g_pending_action, 0);
    if (action) return action;
    static BOOL reported_loss;
    if (!InterlockedCompareExchange(&g_has_tray, 0, 0) && !reported_loss) {
        reported_loss = TRUE;
        return 6;
    }
    return bloop_open_requested() ? ACT_OPEN : ACT_NONE;
}

int bloop_hotkey_set(int slot, int mods, int vk) {
    if (slot < 0 || slot > 2 || !g_hwnd || !IsWindow(g_hwnd)) return -1;
    return (int)SendMessageW(g_hwnd, WM_BIND, slot, MAKELPARAM(mods, vk));
}

static int bind_slot(HWND hwnd, int slot, int mods, int vk) {
    if (slot < 0 || slot > 2) return -1;
    UINT old = g_bound[slot], binding = MAKELONG(mods, vk);
    if (old && binding == g_binding[slot]) return 0;
    UINT id = HOTKEY_ID_BASE + slot;
    if (old == id) id += 3;
    UINT wmods = 0;
    if (mods & 1) wmods |= MOD_CONTROL;
    if (mods & 2) wmods |= MOD_ALT;
    if (mods & 4) wmods |= MOD_SHIFT;
    if (mods & 8) wmods |= MOD_WIN;
    // Reserve first. A failed replacement must leave the working registration live.
    if (vk && !RegisterHotKey(hwnd, id, wmods | MOD_NOREPEAT, (UINT)vk)) {
        DWORD err = GetLastError();
        return err ? (int)err : -1;
    }
    if (old && !UnregisterHotKey(hwnd, old)) {
        DWORD err = GetLastError();
        if (vk) UnregisterHotKey(hwnd, id);
        return err ? (int)err : -1;
    }
    g_bound[slot] = vk ? id : 0;
    g_binding[slot] = binding;
    return 0;
}

int bloop_hotkey_count(int slot) {
    if (slot < 0 || slot > 2) return -1;
    return (int)InterlockedCompareExchange(&g_hotkey_count[slot], 0, 0);
}

static volatile LONG g_pick_state = 0;
static char g_pick_path[1024] = "";
static HANDLE g_pick_thread = NULL;

static DWORD WINAPI pick_thread(LPVOID param) {
    (void)param;
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    char result[1024];
    result[0] = '\0';
    int ok = 0;
    BROWSEINFOW bi;
    memset(&bi, 0, sizeof(bi));
    bi.hwndOwner = g_hwnd;
    bi.lpszTitle = L"Choose a folder for Bloop recordings";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_DONTGOBELOWDOMAIN;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (pidl) {
        wchar_t wp[1024];
        if (SHGetPathFromIDListW(pidl, wp)) {
            int need = WideCharToMultiByte(CP_UTF8, 0, wp, -1, result, (int)sizeof(result), NULL, NULL);
            if (need > 0) ok = 1;
        }
        CoTaskMemFree(pidl);
    }
    if (ok) {
        size_t n = strlen(result);
        if (n >= sizeof(g_pick_path)) n = sizeof(g_pick_path) - 1;
        memcpy(g_pick_path, result, n);
        g_pick_path[n] = '\0';
        InterlockedExchange(&g_pick_state, 2);
    } else {
        InterlockedExchange(&g_pick_state, 3);
    }
    if (hr == S_OK || hr == S_FALSE) CoUninitialize();
    return 0;
}

int bloop_pick_folder_async(void) {
    if (InterlockedCompareExchange(&g_pick_state, 0, 0) == 1) return -1;
    if (!g_hwnd) return -2;
    if (g_pick_thread) {
        CloseHandle(g_pick_thread);
        g_pick_thread = NULL;
    }
    g_pick_path[0] = '\0';
    InterlockedExchange(&g_pick_state, 1);
    g_pick_thread = CreateThread(NULL, 0, pick_thread, NULL, 0, NULL);
    if (!g_pick_thread) {
        InterlockedExchange(&g_pick_state, 0);
        set_err();
        return -3;
    }
    return 0;
}

int bloop_pick_folder_poll(char *buf, size_t cap) {
    if (!buf || cap == 0) return -4;
    LONG st = InterlockedCompareExchange(&g_pick_state, 0, 0);
    if (st == 1) return 0;
    if (st == 2) {
        size_t n = strlen(g_pick_path);
        if (n >= cap) n = cap - 1;
        memcpy(buf, g_pick_path, n);
        if (n < cap) buf[n] = '\0';
        InterlockedExchange(&g_pick_state, 0);
        return (int)n;
    }
    if (st == 3) {
        InterlockedExchange(&g_pick_state, 0);
        return -1;
    }
    return -2;
}

static void cap_append(char *buf, size_t cap, size_t *n, const char *s) {
    while (*s && *n + 1 < cap) {
        buf[*n] = *s;
        (*n)++;
        s++;
    }
    if (cap > 0) buf[*n] = '\0';
}

static void cap_vk_name(int vk, char *out, size_t cap) {
    if (vk >= VK_F1 && vk <= VK_F24) {
        int num = vk - VK_F1 + 1;
        char tmp[4];
        tmp[0] = 'F';
        if (num < 10) {
            tmp[1] = (char)('0' + num);
            tmp[2] = '\0';
        } else {
            tmp[1] = (char)('0' + num / 10);
            tmp[2] = (char)('0' + num % 10);
            tmp[3] = '\0';
        }
        lstrcpynA(out, tmp, (int)cap);
        return;
    }
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
        if (cap > 1) {
            out[0] = (char)vk;
            out[1] = '\0';
        } else if (cap > 0) {
            out[0] = '\0';
        }
        return;
    }
    const char *name = "";
    switch (vk) {
    case VK_SPACE: name = "Space"; break;
    case VK_TAB: name = "Tab"; break;
    case VK_RETURN: name = "Enter"; break;
    case VK_BACK: name = "Backspace"; break;
    case VK_DELETE: name = "Delete"; break;
    case VK_INSERT: name = "Insert"; break;
    case VK_HOME: name = "Home"; break;
    case VK_END: name = "End"; break;
    case VK_PRIOR: name = "PageUp"; break;
    case VK_NEXT: name = "PageDown"; break;
    case VK_LEFT: name = "Left"; break;
    case VK_UP: name = "Up"; break;
    case VK_RIGHT: name = "Right"; break;
    case VK_DOWN: name = "Down"; break;
    default: break;
    }
    lstrcpynA(out, name, (int)cap);
}

static int cap_format(char *buf, size_t cap) {
    LONG mods = InterlockedCompareExchange(&g_cap_mods, 0, 0);
    LONG vk = InterlockedCompareExchange(&g_cap_vk, 0, 0);
    size_t n = 0;
    if (cap > 0) buf[0] = '\0';
    int first = 1;
    if (mods & 1) { if (!first) cap_append(buf, cap, &n, "+"); cap_append(buf, cap, &n, "Ctrl"); first = 0; }
    if (mods & 2) { if (!first) cap_append(buf, cap, &n, "+"); cap_append(buf, cap, &n, "Alt"); first = 0; }
    if (mods & 4) { if (!first) cap_append(buf, cap, &n, "+"); cap_append(buf, cap, &n, "Shift"); first = 0; }
    if (mods & 8) { if (!first) cap_append(buf, cap, &n, "+"); cap_append(buf, cap, &n, "Win"); first = 0; }
    if (!first) cap_append(buf, cap, &n, "+");
    char name[16];
    cap_vk_name((int)vk, name, sizeof(name));
    cap_append(buf, cap, &n, name);
    return (int)n;
}

static HHOOK capture_hook;

static int held_mods;

static BOOL CALLBACK find_app(HWND hwnd, LPARAM unused) {
    (void)unused;
    if (hwnd == g_hwnd || !IsWindowVisible(hwnd)) return TRUE;
    DWORD pid;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;
    wchar_t cls[64], title[128];
    if (GetClassNameW(hwnd, cls, 64) && !lstrcmpW(cls, L"BloodUiWindowClass") &&
        GetWindowTextW(hwnd, title, 128) && !lstrcmpW(title, BLOOP_TITLE)) {
        capture_window = hwnd;
        return FALSE;
    }
    return TRUE;
}

static LRESULT CALLBACK capture_message(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && wp == PM_REMOVE && InterlockedCompareExchange(&g_cap_state, 0, 0) == 1) {
        MSG *m = (MSG *)lp;
        if (m->hwnd == capture_window && m->message >= WM_KEYFIRST && m->message <= WM_KEYLAST) {
            int key = (int)m->wParam;
            int down = m->message == WM_KEYDOWN || m->message == WM_SYSKEYDOWN;
            int up = m->message == WM_KEYUP || m->message == WM_SYSKEYUP;
            int mod = key == VK_CONTROL || key == VK_LCONTROL || key == VK_RCONTROL ? 1 :
                      key == VK_MENU || key == VK_LMENU || key == VK_RMENU ? 2 :
                      key == VK_SHIFT || key == VK_LSHIFT || key == VK_RSHIFT ? 4 :
                      key == VK_LWIN || key == VK_RWIN ? 8 : 0;
            if (mod && down) held_mods |= mod;
            if (mod && up) held_mods &= ~mod;
            if (!mod && down && !(m->lParam & (1L << 30))) {
                char name[16];
                cap_vk_name(key, name, sizeof(name));
                int mods = held_mods;
                if (GetKeyState(VK_CONTROL) < 0) mods |= 1;
                if (GetKeyState(VK_MENU) < 0) mods |= 2;
                if (GetKeyState(VK_SHIFT) < 0) mods |= 4;
                if (GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) mods |= 8;
                InterlockedExchange(&g_cap_mods, mods);
                InterlockedExchange(&g_cap_vk, key);
                InterlockedCompareExchange(&g_cap_state, key == VK_ESCAPE ? 3 : name[0] ? 2 : 4, 1);
            }
            m->message = WM_NULL;
        }
    }
    return CallNextHookEx(NULL, code, wp, lp);
}

int bloop_capture_cancel(void) {
    InterlockedExchange(&g_cap_state, 0);
    if (capture_hook) UnhookWindowsHookEx(capture_hook);
    capture_hook = NULL;
    return 0;
}

static DWORD g_cap_started;

int bloop_capture_begin(void) {
    bloop_capture_cancel();
    // Hold the capture flag across re-arm so a global hotkey cannot fire an
    // action between unhooking the old hook and installing the new one.
    InterlockedExchange(&g_cap_state, 1);
    capture_window = NULL;
    EnumWindows(find_app, 0);
    if (!capture_window) { InterlockedExchange(&g_cap_state, 0); return -1; }
    held_mods = 0;
    DWORD tid = GetWindowThreadProcessId(capture_window, NULL);
    if (!tid) { InterlockedExchange(&g_cap_state, 0); return -2; }
    capture_hook = SetWindowsHookExW(WH_GETMESSAGE, capture_message, NULL, tid);
    if (!capture_hook) { InterlockedExchange(&g_cap_state, 0); return -3; }
    g_cap_started = GetTickCount();
    return 0;
}

int bloop_capture_poll(char *buf, size_t cap) {
    if (!buf || cap == 0) return -4;
    LONG st = InterlockedCompareExchange(&g_cap_state, 0, 0);
    if (st == 1) {
        if (GetTickCount() - g_cap_started > 15000) st = -1;
        else {
            GUITHREADINFO info = {sizeof(info)};
            if (GetGUIThreadInfo(GetWindowThreadProcessId(capture_window, NULL), &info) &&
                info.hwndActive == capture_window) return 0;
        }
    }
    int result = st == 2 ? cap_format(buf, cap) : st == 4 ? -2 : -1;
    bloop_capture_cancel();
    return result;
}

static BOOL real_dir(const wchar_t *path) {
    if (!CreateDirectoryW(path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) return FALSE;
    DWORD attr = GetFileAttributesW(path);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) && !(attr & FILE_ATTRIBUTE_REPARSE_POINT);
}

static BOOL identical(const wchar_t *path, const BYTE *data, DWORD size) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    BYTE chunk[32768];
    BOOL ok = GetFileSize(f, NULL) == size;
    while (ok && size) {
        DWORD n = size < sizeof(chunk) ? size : sizeof(chunk), got;
        ok = ReadFile(f, chunk, n, &got, NULL) && got == n && !memcmp(chunk, data, n);
        data += n;
        size -= n;
    }
    CloseHandle(f);
    return ok;
}

static BOOL unpack_runtime(wchar_t *dir) {
    static const wchar_t *names[] = {L"avcodec-63.dll", L"avformat-63.dll", L"avutil-61.dll",
        L"swscale-10.dll", L"swresample-7.dll", L"LICENSE.txt", L".provisioned"};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", dir, MAX_PATH);
    if (!n || n > MAX_PATH - 100 || dir[1] != L':' || dir[2] != L'\\') return FALSE;
    lstrcatW(dir, L"\\Bloop");
    if (!real_dir(dir)) return FALSE;
    lstrcatW(dir, L"\\Blood-v1");
    if (!real_dir(dir)) return FALSE;
    wchar_t runtime[MAX_PATH], path[MAX_PATH], tmp[MAX_PATH];
    wsprintfW(runtime, L"%s\\runtime", dir);
    if (!real_dir(runtime)) return FALSE;
    for (int i = 0; i < 7; ++i) {
        HRSRC res = FindResourceW(NULL, MAKEINTRESOURCEW(201 + i), RT_RCDATA);
        if (!res) return FALSE;
        const BYTE *data = LockResource(LoadResource(NULL, res));
        DWORD size = SizeofResource(NULL, res);
        if (!data || !size) return FALSE;
        wsprintfW(path, L"%s\\%s", runtime, names[i]);
        DWORD attr = GetFileAttributesW(path);
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return FALSE;
        if (identical(path, data, size)) continue;
        wsprintfW(tmp, L"%s\\tmp-%lu-%llu", runtime, GetCurrentProcessId(), GetTickCount64());
        HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f == INVALID_HANDLE_VALUE) return FALSE;
        DWORD written;
        BOOL ok = WriteFile(f, data, size, &written, NULL) && written == size;
        CloseHandle(f);
        if (!ok || !identical(tmp, data, size) || !MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileW(tmp);
            return FALSE;
        }
    }

    wchar_t lic[MAX_PATH];
    wsprintfW(lic, L"%s\\licenses", dir);
    if (real_dir(lic)) {
        static const struct { int id; const wchar_t *name; } docs[] = {
            {208, L"LICENSE.txt"}, {209, L"BLOOD-LICENSE.txt"},
            {210, L"Cinzel-OFL.txt"}, {211, L"FFmpeg-LGPLv3.txt"}
        };
        for (int i = 0; i < 4; ++i) {
            HRSRC res = FindResourceW(NULL, MAKEINTRESOURCEW(docs[i].id), RT_RCDATA);
            if (!res) continue;
            DWORD sz = SizeofResource(NULL, res);
            const BYTE *data = LockResource(LoadResource(NULL, res));
            if (!data || !sz) continue;
            wsprintfW(path, L"%s\\%s", lic, docs[i].name);
            if (identical(path, data, sz)) continue;
            wsprintfW(tmp, L"%s\\tmp-%lu-%llu", lic, GetCurrentProcessId(), GetTickCount64());
            HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
            if (f == INVALID_HANDLE_VALUE) continue;
            DWORD written;
            BOOL ok = WriteFile(f, data, sz, &written, NULL) && written == sz;
            CloseHandle(f);
            if (!ok || !identical(tmp, data, sz) || !MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING)) DeleteFileW(tmp);
        }
    }
    return TRUE;
}

int bloop_exe_dir(char *buf, size_t cap, int interactive) {
    if (FindResourceW(NULL, MAKEINTRESOURCEW(201), RT_RCDATA)) {
        wchar_t dir[MAX_PATH];
        while (!unpack_runtime(dir)) {
            if (!interactive || !bloop_panel(0,
                L"Bloop media setup",
                L"Bloop couldn't install or repair its bundled media files.\n\n"
                L"Check free space and write access to %LOCALAPPDATA%\\Bloop\\Blood-v1. "
                L"Close any other copy of Bloop, then restart Bloop to repair offline.")) return -1;
        }
        int len = WideCharToMultiByte(CP_UTF8, 0, dir, -1, buf, (int)cap, NULL, NULL);
        for (int i = 0; i < len; i++) if (buf[i] == '\\') buf[i] = '/';
        return len - 1;
    }
    if (!buf || cap == 0) return -1;
    wchar_t wpath[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, wpath, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return -1;
    int last = -1;
    for (DWORD i = 0; i < n; i++) {
        if (wpath[i] == L'\\') last = (int)i;
    }
    if (last <= 0) return -1;
    wpath[last] = L'\0';
    int need = WideCharToMultiByte(CP_UTF8, 0, wpath, -1, NULL, 0, NULL, NULL);
    if (need <= 0) return -1;
    if ((size_t)need > cap) return -1;
    int wrote = WideCharToMultiByte(CP_UTF8, 0, wpath, -1, buf, need, NULL, NULL);
    if (wrote <= 0) return -1;
    for (int i = 0; i < wrote - 1; i++) {
        if (buf[i] == '\\') buf[i] = '/';
    }
    return wrote - 1;
}

static const unsigned char brand_font[] = {
#embed "../assets/fonts/Cinzel-Bold.ttf"
};
static wchar_t g_font_path[MAX_PATH] = {0};

static void cleanup_font(void) {
    if (*g_font_path) DeleteFileW(g_font_path);
}

int bloop_font_path(char *buf, size_t cap) {
    if (!buf || cap == 0) return -1;
    if (!*g_font_path) {
        wchar_t dir[MAX_PATH], path[MAX_PATH];
        DWORD n = GetTempPathW(MAX_PATH, dir);
        if (!n || n + 48 >= MAX_PATH) return -1;
        wsprintfW(path, L"%lsbloop-%lu-font.ttf", dir, (unsigned long)GetCurrentProcessId());
        HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, NULL);
        if (f == INVALID_HANDLE_VALUE) {
            DeleteFileW(path);
            f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, NULL);
            if (f == INVALID_HANDLE_VALUE) return -1;
        }
        DWORD written = 0;
        BOOL ok = WriteFile(f, brand_font, (DWORD)sizeof brand_font, &written, NULL) && written == sizeof brand_font;
        CloseHandle(f);
        if (!ok || !identical(path, brand_font, sizeof brand_font)) { DeleteFileW(path); return -1; }
        lstrcpyW(g_font_path, path);
        atexit(cleanup_font);
    }
    int len = WideCharToMultiByte(CP_UTF8, 0, g_font_path, -1, buf, (int)cap, NULL, NULL);
    if (len <= 0) return -1;
    for (int i = 0; i < len; i++) if (buf[i] == '\\') buf[i] = '/';
    return len - 1;
}

int bloop_icon_rgba(unsigned char *out, size_t cap) {
    if (!out || cap < (size_t)32 * 32 * 4) return -1;
    HMODULE hinst = GetModuleHandleW(NULL);
    HICON icon = (HICON)LoadImageW(hinst, MAKEINTRESOURCEW(101), IMAGE_ICON, 32, 32, 0);
    if (!icon) return -1;
    HDC dc = GetDC(NULL);
    HDC mem = CreateCompatibleDC(dc);
    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = 32;
    bi.bmiHeader.biHeight = -32;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    HBITMAP dib = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    HBITMAP old = dib ? (HBITMAP)SelectObject(mem, dib) : NULL;
    BOOL ok = FALSE;
    if (dib && bits) {
        memset(bits, 0, 32 * 32 * 4);
        ok = DrawIconEx(mem, 0, 0, icon, 32, 32, 0, NULL, DI_NORMAL);
        if (ok) {
            const unsigned char *p = (const unsigned char *)bits;
            for (int i = 0; i < 32 * 32; i++) {
                out[i * 4 + 0] = p[i * 4 + 2];
                out[i * 4 + 1] = p[i * 4 + 1];
                out[i * 4 + 2] = p[i * 4 + 0];
                out[i * 4 + 3] = p[i * 4 + 3];
            }
        }
    }
    if (old) SelectObject(mem, old);
    if (dib) DeleteObject(dib);
    DeleteDC(mem);
    ReleaseDC(NULL, dc);
    DestroyIcon(icon);
    return ok ? 0 : -1;
}

enum {
    BLOOP_M_SHOT = 1, BLOOP_M_REC, BLOOP_M_CLIP, BLOOP_M_QUIT,
    BLOOP_M_ADV, BLOOP_M_REDO, BLOOP_M_REPAIR,
    BLOOP_M_DARK, BLOOP_M_LIGHT, BLOOP_M_DETAIL,
    BLOOP_M_ABOUT, BLOOP_M_HOME
};

static void menu_item(HMENU m, int id, const wchar_t *label, int enabled, int checked) {
    UINT flags = MF_STRING | (enabled ? MF_ENABLED : MF_GRAYED) | (checked ? MF_CHECKED : 0);
    AppendMenuW(m, flags, (UINT_PTR)id, label);
}

int bloop_menu_popup(int menu, int state) {
    if (menu < 1 || menu > 4) return 0;
    HWND owner = GetForegroundWindow();
    if (!owner || !IsWindow(owner)) owner = FindWindowW(NULL, BLOOP_TITLE);
    if (!owner || !IsWindow(owner)) return 0;
    HMENU h = CreatePopupMenu();
    if (!h) return 0;
    int dark = (state & 4) != 0;
    int recording = (state & 16) != 0;
    if (menu == 1) {
        menu_item(h, BLOOP_M_SHOT, L"Screenshot", 1, 0);
        menu_item(h, BLOOP_M_REC, recording ? L"Stop recording" : L"Start recording", 1, 0);
        menu_item(h, BLOOP_M_CLIP, L"Save clip", 1, 0);
        AppendMenuW(h, MF_SEPARATOR, 0, NULL);
        menu_item(h, BLOOP_M_QUIT, L"Quit", 1, 0);
    } else if (menu == 2) {
        menu_item(h, BLOOP_M_ADV, L"Advanced settings", 1, 0);
        menu_item(h, BLOOP_M_REDO, L"Redo setup", 1, 0);
        menu_item(h, BLOOP_M_REPAIR, L"Repair media files", (state & 2) == 0, 0);
    } else if (menu == 3) {
        menu_item(h, BLOOP_M_DARK, L"Dark theme", 1, dark);
        menu_item(h, BLOOP_M_LIGHT, L"Light theme", 1, !dark);
        AppendMenuW(h, MF_SEPARATOR, 0, NULL);
        menu_item(h, BLOOP_M_DETAIL, L"Show diagnostics", 1, (state & 8) != 0);
    } else {
        menu_item(h, BLOOP_M_ABOUT, L"About Bloop", 1, 0);
        menu_item(h, BLOOP_M_HOME, L"github.com/nathwn12", 1, 0);
    }
    POINT pt;
    POINT org = {0, 0};
    RECT cr;
    if (!GetCursorPos(&pt)) pt = (POINT){0, 0};
    UINT dpi = GetDpiForWindow(owner);
    if (!dpi) dpi = 96;
    int bar_h = MulDiv(72, (int)dpi, 96), menu_w = MulDiv(224, (int)dpi, 96);
    if (GetClientRect(owner, &cr) && ClientToScreen(owner, &org)) pt.y = org.y + bar_h;
    else { RECT wr; if (GetWindowRect(owner, &wr)) { pt.x = wr.left + 12; pt.y = wr.top + MulDiv(96, (int)dpi, 96); } }
    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi)) {
        if (pt.x + menu_w > mi.rcWork.right) pt.x = mi.rcWork.right - menu_w - 4;
        if (pt.x < mi.rcWork.left) pt.x = mi.rcWork.left;
        if (pt.y + MulDiv(220, (int)dpi, 96) > mi.rcWork.bottom && org.y > 0) pt.y = org.y + 4;
    }
    int cmd = (int)TrackPopupMenuEx(h, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY,
                                    pt.x, pt.y, owner, NULL);
    DestroyMenu(h);
    return cmd;
}

extern uint64_t bloop_window(void);

static const wchar_t *about_text(void) {
    return L"Bloop " BLOOP_VERSION_W L" \u00B7 Continuous replay, recording and screenshots\n\n"
        L"Created by:\t@nathwn12\n"
        L"GitHub:\tgithub.com/nathwn12\n"
        L"License:\tMIT License \u00B7 \u00A9 2026 nathwn12\n\n"
        L"Blood:\t\u00A9 2026 Anomaly \u00B7 MIT License\n"
        L"Cinzel:\tSIL Open Font License 1.1\n"
        L"FFmpeg:\tLGPL v3+";
}

int bloop_about(void) {
    return bloop_panel(bloop_window(), L"About Bloop", about_text());
}

int bloop_about_shot(const wchar_t *path) {
    return panel_run((HWND)(uintptr_t)bloop_window(), L"About Bloop", about_text(), path);
}

int bloop_open_home(void) {
    HINSTANCE r = ShellExecuteW(NULL, L"open", L"https://github.com/nathwn12/bloop", NULL, NULL, SW_SHOWNORMAL);
    return (INT_PTR)r > 32 ? 0 : -1;
}
