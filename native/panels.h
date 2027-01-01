#pragma once
#include <windowsx.h>
#include <richedit.h>
#include <limits.h>
#include <stdint.h>
#include <wchar.h>

// Dark branded detail panel, matching BLEEK's native About convention:
// RGB(14,10,11) canvas, RGB(37,24,31) 48px header with 3px crimson accent,
// RGB(70,52,59) border, owner-drawn dark Close button, RichEdit body.

typedef struct {
    HWND body, close;
    HFONT heading, button;
    const wchar_t *title;
    const wchar_t *shot_path;
    const wchar_t *text;
    int done;
} panel_state;

static int panel_px(HWND w, int n) { return MulDiv(n, GetDpiForWindow(w), 96); }

static void panel_fill(HDC dc, RECT r, COLORREF color) {
    SetDCBrushColor(dc, color);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
}

static HFONT panel_font(HWND w, int size) {
    return CreateFontW(-panel_px(w, size), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
}

static void panel_layout(HWND w, panel_state *p) {
    RECT r;
    GetClientRect(w, &r);
    int pad = panel_px(w, 16), h = panel_px(w, 30);
    MoveWindow(p->close, r.right - pad - h, panel_px(w, 11), h, h, TRUE);
    if (p->body) MoveWindow(p->body, pad, panel_px(w, 62), max(1, r.right - 2 * pad),
               max(1, r.bottom - panel_px(w, 26) - panel_px(w, 62)), TRUE);
    InvalidateRect(w, NULL, TRUE);
}

static void panel_content(HWND body, const wchar_t *text) {
    UINT dpi = GetDpiForWindow(body);
    if (!dpi) dpi = 96;
    CHARFORMAT2W cf = {0};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_BOLD;
    cf.yHeight = 173;
    cf.crTextColor = RGB(243, 227, 224);
    lstrcpyW(cf.szFaceName, L"Segoe UI");
    SendMessageW(body, WM_SETREDRAW, FALSE, 0);
    SendMessageW(body, EM_SETBKGNDCOLOR, 0, RGB(14, 10, 11));
    int inset = 4 * 15;
    SendMessageW(body, EM_SETMARGINS, EC_LEFTMARGIN, (LPARAM)MAKELPARAM(inset, 0));
    SendMessageW(body, EM_EXLIMITTEXT, 0, INT_MAX);
    SendMessageW(body, EM_SETCHARFORMAT, SCF_DEFAULT, (LPARAM)&cf);
    SendMessageW(body, EM_REPLACESEL, FALSE, (LPARAM)text);

    PARAFORMAT2 pf = {0};
    pf.cbSize = sizeof(pf);
    pf.dwMask = PFM_SPACEAFTER | PFM_TABSTOPS;
    pf.dySpaceAfter = 90;
    pf.cTabCount = 1;
    pf.rgxTabs[0] = 1800;
    SendMessageW(body, EM_SETSEL, 0, -1);
    SendMessageW(body, EM_SETPARAFORMAT, 0, (LPARAM)&pf);
    cf.dwMask = CFM_COLOR | CFM_BOLD;
    cf.crTextColor = RGB(185, 159, 163);
    cf.dwEffects = CFE_BOLD;
    LONG pos = 0;
    const wchar_t *p = text;
    while (*p) {
        size_t len = wcscspn(p, L"\r\n");
        if (len >= (size_t)(LONG_MAX - pos)) break;
        const wchar_t *tab = wmemchr(p, L'\t', len);
        if (tab && tab > p && tab[-1] == L':') {
            SendMessageW(body, EM_SETSEL, pos, pos + (tab - p));
            SendMessageW(body, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
        }
        pos += (LONG)len + 1;
        p += len;
        if (*p == L'\r') ++p;
        if (*p == L'\n') ++p;
    }
    SendMessageW(body, EM_SETSEL, 0, 0);
    SendMessageW(body, EM_SETREADONLY, TRUE, 0);
    SendMessageW(body, WM_VSCROLL, SB_TOP, 0);
    SendMessageW(body, WM_SETREDRAW, TRUE, 0);
}


static void panel_paint_body(HDC dc, HWND w, const wchar_t *text) {
    if (!text) return;
    HFONT font = panel_font(w, 12);
    HGDIOBJ old = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    int left = panel_px(w, 76), tab = panel_px(w, 196);
    int step = panel_px(w, 21), y = panel_px(w, 104);
    const wchar_t *p = text;
    int row = 0;
    while (*p) {
        size_t len = wcscspn(p, L"\r\n");
        if (len) {
            const wchar_t *tabp = wmemchr(p, L'\t', len);
            int is_label = (tabp && tabp > p && tabp[-1] == L':');
            SetTextColor(dc, is_label ? RGB(185, 159, 163) : RGB(243, 227, 224));
            if (tabp) {
                RECT r1 = {left, y, tab, y + step};
                RECT r2 = {tab, y, panel_px(w, 460), y + step};
                wchar_t buf[128];
                size_t n1 = (size_t)(tabp - p);
                if (n1 >= 128) n1 = 127;
                wmemcpy(buf, p, n1); buf[n1] = 0;
                DrawTextW(dc, buf, -1, &r1, DT_SINGLELINE | DT_NOPREFIX | DT_VCENTER);
                size_t n2 = len - n1 - 1;
                if (n2 >= 128) n2 = 127;
                wmemcpy(buf, tabp + 1, n2); buf[n2] = 0;
                DrawTextW(dc, buf, -1, &r2, DT_SINGLELINE | DT_NOPREFIX | DT_VCENTER);
            } else {
                RECT r = {left, y, panel_px(w, 460), y + step};
                wchar_t buf[256];
                if (len >= 256) len = 255;
                wmemcpy(buf, p, len); buf[len] = 0;
                DrawTextW(dc, buf, -1, &r, DT_SINGLELINE | DT_NOPREFIX | DT_VCENTER);
            }
            y += step;
            if (row == 0 || row == 3) y += panel_px(w, 21);
            row++;
        }
        p += len;
        if (*p == L'\r') ++p;
        if (*p == L'\n') ++p;
    }
    SelectObject(dc, old);
    DeleteObject(font);
}

static LRESULT CALLBACK panel_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    panel_state *p = (panel_state *)GetWindowLongPtrW(w, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        p = (panel_state *)((CREATESTRUCTW *)lp)->lpCreateParams;
        SetWindowLongPtrW(w, GWLP_USERDATA, (LONG_PTR)p);
    }
    if (!p) return DefWindowProcW(w, msg, wp, lp);
    switch (msg) {
    case WM_CLOSE:
        PostMessageW(w, WM_NULL, 0, 0);
        p->done = 1;
        return 0;
    case WM_DESTROY:
        p->done = 1;
        return 0;
    case WM_COMMAND:
        if (HIWORD(wp) == BN_CLICKED && lp && (HWND)lp == p->close) {
            PostMessageW(w, WM_NULL, 0, 0);
            p->done = 1;
        }
        return 0;
    case WM_NCHITTEST: {
        POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(w, &pt);
        if (pt.y < panel_px(w, 48) && ChildWindowFromPoint(w, pt) == w) return HTCAPTION;
        return HTCLIENT;
    }
    case WM_DPICHANGED: {
        RECT *r = (RECT *)lp;
        DeleteObject(p->heading);
        DeleteObject(p->button);
        p->heading = panel_font(w, 16);
        p->button = panel_font(w, 13);
        SetWindowPos(w, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        if (p->text && p->body) panel_content(p->body, p->text);
        panel_layout(w, p);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        RECT r;
        GetClientRect(w, &r);
        panel_fill(dc, r, RGB(70, 52, 59));
        InflateRect(&r, -1, -1);
        panel_fill(dc, r, RGB(14, 10, 11));
        r.bottom = panel_px(w, 48);
        panel_fill(dc, r, RGB(37, 24, 31));
        int pad = panel_px(w, 16);
        RECT mark = {pad, panel_px(w, 15), pad + panel_px(w, 3), panel_px(w, 33)};
        panel_fill(dc, mark, RGB(249, 114, 110));
        r.left = pad + panel_px(w, 11);
        r.right -= panel_px(w, 52);
        HGDIOBJ old = SelectObject(dc, p->heading);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(243, 227, 224));
        DrawTextW(dc, p->title, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, old);
        if (p->shot_path) panel_paint_body(dc, w, p->text);
        EndPaint(w, &ps);
        return 0;
    }
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT *d = (DRAWITEMSTRUCT *)lp;
        RECT r = d->rcItem;
        BOOL close = d->hwndItem == p->close;
        BOOL down = !!(d->itemState & ODS_SELECTED);
        panel_fill(d->hDC, r, (d->itemState & ODS_FOCUS) ? RGB(249, 114, 110) : RGB(37, 24, 31));
        InflateRect(&r, -panel_px(w, 2), -panel_px(w, 2));
        panel_fill(d->hDC, r, down ? RGB(105, 58, 67) : RGB(46, 34, 38));
        HGDIOBJ old = SelectObject(d->hDC, close ? p->heading : p->button);
        SetBkMode(d->hDC, TRANSPARENT);
        SetTextColor(d->hDC, RGB(243, 227, 224));
        DrawTextW(d->hDC, close ? L"\x00D7" : L"Close", -1, &r, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        SelectObject(d->hDC, old);
        return TRUE;
    }
    }
    return DefWindowProcW(w, msg, wp, lp);
}

extern int bloop_capture_png(uint64_t hwnd, const wchar_t *path);

static int panel_run(HWND owner, const wchar_t *title, const wchar_t *text, const wchar_t *shot_path) {
    if (owner && !(owner = GetAncestor(owner, GA_ROOT))) return 0;
    WNDCLASSW wc = {0};
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    wc.lpfnWndProc = panel_proc;
    wc.lpszClassName = L"Bloop.DetailPanel";
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return 0;
    MONITORINFO mi = {0};
    mi.cbSize = sizeof(mi);
    HWND mon = owner ? owner : GetForegroundWindow();
    if (!GetMonitorInfoW(MonitorFromWindow(mon, MONITOR_DEFAULTTONEAREST), &mi)) return 0;
    RECT a = mi.rcWork, r = a;
    if (owner && !IsIconic(owner)) GetWindowRect(owner, &r);
    UINT dpi = owner ? GetDpiForWindow(owner) : GetDpiForSystem();
    BOOL about = title && !wcscmp(title, L"About Bloop");
    int width = min(a.right - a.left, MulDiv(about ? 476 : 460, dpi, 96));
    int height = min(a.bottom - a.top, MulDiv(about ? 350 : 240, dpi, 96));
    int x = max(a.left, min(a.right - width, (r.left + r.right - width) / 2));
    int y = max(a.top, min(a.bottom - height, (r.top + r.bottom - height) / 2));
    HMODULE rich = LoadLibraryExW(L"Msftedit.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!rich) return 0;
    panel_state p = {0};
    p.title = title ? title : L"Bloop";
    p.shot_path = shot_path;
    p.text = text;
    HWND w = CreateWindowExW(WS_EX_CONTROLPARENT, wc.lpszClassName, p.title,
        WS_POPUP | WS_CLIPCHILDREN, x, y, width, height, owner, NULL, wc.hInstance, &p);
    int result = 0;
    if (w) {
        p.heading = panel_font(w, 16);
        p.button = panel_font(w, 13);
        p.body = CreateWindowExW(0, L"RICHEDIT50W", L"", WS_CHILD | (shot_path ? 0 : WS_VISIBLE) | WS_TABSTOP |
            WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_NOHIDESEL, 0, 0, 0, 0, w, NULL, wc.hInstance, NULL);
        p.close = CreateWindowExW(0, L"BUTTON", L"Close",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, w, (HMENU)(INT_PTR)100,
            wc.hInstance, NULL);
        if (p.body && p.close) {
            panel_layout(w, &p);
            panel_content(p.body, text ? text : L"");
            HWND focus = GetFocus();
            BOOL disable = owner && IsWindowEnabled(owner);
            if (disable) EnableWindow(owner, FALSE);
            ShowWindow(w, SW_SHOW);
            SetFocus(p.body);
            MSG m;
            result = 1;
            if (p.shot_path) {
                InvalidateRect(w, NULL, TRUE);
                UpdateWindow(w);
                Sleep(400);
                result = bloop_capture_png((uint64_t)(uintptr_t)w, p.shot_path);
                p.done = 1;
            }
            while (!p.done) {
                int status = GetMessageW(&m, NULL, 0, 0);
                if (status <= 0) {
                    if (!status) PostQuitMessage((int)m.wParam);
                    result = 0;
                    break;
                }
                if (p.done) {
                    TranslateMessage(&m);
                    DispatchMessageW(&m);
                    break;
                }
                if (m.message == WM_KEYDOWN && (m.hwnd == w || IsChild(w, m.hwnd))) {
                    if (m.wParam == VK_ESCAPE || m.wParam == VK_RETURN) break;
                    if (m.wParam == VK_TAB) {
                        SetFocus(GetNextDlgTabItem(w, m.hwnd, GetKeyState(VK_SHIFT) < 0));
                        continue;
                    }
                }
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
            if (!IsWindow(w)) result = 0;
            if (disable && IsWindow(owner)) {
                EnableWindow(owner, TRUE);
                if (GetActiveWindow() == w) {
                    SetActiveWindow(owner);
                    if (focus == owner || IsChild(owner, focus)) SetFocus(focus);
                }
            }
        }
        if (IsWindow(w)) DestroyWindow(w);
        DeleteObject(p.heading);
        DeleteObject(p.button);
    }
    FreeLibrary(rich);
    return result == 1;
}

int bloop_panel(uint64_t owner, const wchar_t *title, const wchar_t *text) {
    return panel_run((HWND)(uintptr_t)owner, title, text, NULL);
}
