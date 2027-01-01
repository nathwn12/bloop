#define INITGUID
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dxgi1_2.h>
#include <d3d11.h>
#include <string.h>
#include <stdio.h>
#include <wchar.h>

typedef struct BloopCapMeta {
    unsigned int width;
    unsigned int height;
    unsigned int pitch;
    unsigned int status;
    unsigned long long frame_no;
    long long qpc;
    long long frame_qpc;
    long long staging_qpc;
    unsigned int staging_ms100;
    unsigned int reserved;
} BloopCapMeta;

static IDXGIFactory1 *g_factory = NULL;
static IDXGIAdapter1 *g_adapter = NULL;
static IDXGIOutput *g_output = NULL;

#define BLOOP_CAP_MAX_ADAPTERS 8
#define BLOOP_CAP_MAX_OUTPUTS 16

typedef struct BloopCapAdapterInfo {
    unsigned int vendor_id;
    unsigned int device_id;
    unsigned int flags;
    unsigned int outputs;
    char name[256];
} BloopCapAdapterInfo;

static BloopCapAdapterInfo g_adapters[BLOOP_CAP_MAX_ADAPTERS];
static int g_adapter_count = -1;

// Enumerate once on first query. Uses a temporary factory so the active capture
// device tree is never disturbed; cached results survive capture open/close.
static void ensure_adapters(void) {
    if (g_adapter_count >= 0) return;
    g_adapter_count = 0;
    IDXGIFactory1 *fac = NULL;
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&fac)) || !fac) return;
    for (UINT idx = 0; idx < BLOOP_CAP_MAX_ADAPTERS; idx++) {
        IDXGIAdapter1 *ad = NULL;
        if (FAILED(fac->lpVtbl->EnumAdapters1(fac, idx, &ad)) || !ad) break;
        DXGI_ADAPTER_DESC1 desc;
        memset(&desc, 0, sizeof(desc));
        if (SUCCEEDED(ad->lpVtbl->GetDesc1(ad, &desc))) {
            BloopCapAdapterInfo *info = &g_adapters[g_adapter_count];
            info->vendor_id = desc.VendorId;
            info->device_id = desc.DeviceId;
            info->flags = desc.Flags;
            info->outputs = 0;
            info->name[0] = '\0';
            size_t wlen = wcslen(desc.Description);
            int nb = WideCharToMultiByte(CP_UTF8, 0, desc.Description, (int)wlen,
                                         info->name, (int)(sizeof(info->name) - 1), NULL, NULL);
            if (nb < 0) nb = 0;
            info->name[nb] = '\0';
            for (UINT o = 0; o < BLOOP_CAP_MAX_OUTPUTS; o++) {
                IDXGIOutput *out = NULL;
                if (FAILED(ad->lpVtbl->EnumOutputs(ad, o, &out)) || !out) break;
                DXGI_OUTPUT_DESC od;
                memset(&od, 0, sizeof(od));
                if (SUCCEEDED(out->lpVtbl->GetDesc(out, &od)) && od.AttachedToDesktop) {
                    info->outputs++;
                }
                out->lpVtbl->Release(out);
            }
            g_adapter_count++;
        }
        ad->lpVtbl->Release(ad);
    }
    fac->lpVtbl->Release(fac);
}

static const BloopCapAdapterInfo *adapter_at(int index) {
    ensure_adapters();
    if (index < 0 || index >= g_adapter_count) return NULL;
    return &g_adapters[index];
}

int bloop_cap_adapter_count(void) {
    ensure_adapters();
    return g_adapter_count;
}

int bloop_cap_adapter_vendor(int index) {
    const BloopCapAdapterInfo *info = adapter_at(index);
    return info ? (int)info->vendor_id : -1;
}

int bloop_cap_adapter_device(int index) {
    const BloopCapAdapterInfo *info = adapter_at(index);
    return info ? (int)info->device_id : -1;
}

int bloop_cap_adapter_flags(int index) {
    const BloopCapAdapterInfo *info = adapter_at(index);
    return info ? (int)info->flags : -1;
}

int bloop_cap_adapter_name(int index, unsigned char *buf, size_t cap) {
    const BloopCapAdapterInfo *info = adapter_at(index);
    if (!info || !buf || cap == 0) return -1;
    size_t n = strlen(info->name);
    if (n >= cap) n = cap - 1;
    memcpy(buf, info->name, n);
    buf[n] = '\0';
    return (int)n;
}

int bloop_cap_adapter_outputs(int index) {
    const BloopCapAdapterInfo *info = adapter_at(index);
    return info ? (int)info->outputs : -1;
}

// Use the adapter already selected for duplication. No second device or startup scan.
long long bloop_cap_adapter_id(void) {
    DXGI_ADAPTER_DESC1 desc;
    if (!g_adapter || FAILED(g_adapter->lpVtbl->GetDesc1(g_adapter, &desc))) return 0;
    return ((long long)desc.VendorId << 16) | (desc.DeviceId & 0xffff);
}
static ID3D11Device *g_device = NULL;
static ID3D11DeviceContext *g_ctx = NULL;
static IDXGIOutputDuplication *g_dup = NULL;
static ID3D11Texture2D *g_staging = NULL;
static unsigned int g_w = 0;
static unsigned int g_h = 0;
static int g_monitor_index = 0;
static int g_com_inited = 0;
static volatile LONG g_last_hr = 0;
static volatile LONG64 g_frames = 0;
static volatile LONG64 g_timeouts = 0;
static volatile LONG g_recreates = 0;
static volatile LONG g_access_lost = 0;
static LARGE_INTEGER g_qpf = {0};
static char g_stage[64] = "init";
static char g_monitor_name[128] = "";

static void set_hr(HRESULT hr) {
    InterlockedExchange(&g_last_hr, (LONG)hr);
}

static void set_stage(const char *s) {
    size_t n = strlen(s);
    if (n >= sizeof(g_stage)) n = sizeof(g_stage) - 1;
    memcpy(g_stage, s, n);
    g_stage[n] = '\0';
}

static void release_dup(void) {
    if (g_staging) {
        g_staging->lpVtbl->Release(g_staging);
        g_staging = NULL;
    }
    if (g_dup) {
        g_dup->lpVtbl->Release(g_dup);
        g_dup = NULL;
    }
}

static void release_output(void) {
    if (g_output) {
        g_output->lpVtbl->Release(g_output);
        g_output = NULL;
    }
}

static void release_device_tree(void) {
    release_dup();
    release_output();
    if (g_ctx) {
        g_ctx->lpVtbl->Release(g_ctx);
        g_ctx = NULL;
    }
    if (g_device) {
        g_device->lpVtbl->Release(g_device);
        g_device = NULL;
    }
    if (g_adapter) {
        g_adapter->lpVtbl->Release(g_adapter);
        g_adapter = NULL;
    }
    if (g_factory) {
        g_factory->lpVtbl->Release(g_factory);
        g_factory = NULL;
    }
}

static HRESULT create_device_tree(void) {
    HRESULT hr = CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&g_factory);
    if (FAILED(hr)) {
        set_hr(hr);
        set_stage("CreateDXGIFactory1");
        return hr;
    }
    hr = g_factory->lpVtbl->EnumAdapters1(g_factory, 0, &g_adapter);
    if (FAILED(hr)) {
        set_hr(hr);
        set_stage("EnumAdapters1(0)");
        return hr;
    }
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    hr = D3D11CreateDevice((IDXGIAdapter *)g_adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0,
                           D3D11_SDK_VERSION, &g_device, &fl, &g_ctx);
    if (FAILED(hr)) {
        set_hr(hr);
        set_stage("D3D11CreateDevice");
        return hr;
    }
    return S_OK;
}

static HRESULT create_duplication(void) {
    HRESULT hr = g_adapter->lpVtbl->EnumOutputs(g_adapter, (UINT)g_monitor_index, &g_output);
    if (FAILED(hr)) {
        set_hr(hr);
        set_stage("EnumOutputs");
        return hr;
    }
    DXGI_OUTPUT_DESC od;
    memset(&od, 0, sizeof(od));
    hr = g_output->lpVtbl->GetDesc(g_output, &od);
    if (FAILED(hr)) {
        set_hr(hr);
        set_stage("IDXGIOutput::GetDesc");
        return hr;
    }
    if (!od.AttachedToDesktop) {
        set_hr(E_FAIL);
        set_stage("output_not_attached");
        return E_FAIL;
    }
    WideCharToMultiByte(CP_UTF8, 0, od.DeviceName, -1, g_monitor_name, (int)sizeof(g_monitor_name), NULL, NULL);
    IDXGIOutput1 *o1 = NULL;
    hr = g_output->lpVtbl->QueryInterface(g_output, &IID_IDXGIOutput1, (void **)&o1);
    if (FAILED(hr)) {
        set_hr(hr);
        set_stage("QI IDXGIOutput1");
        return hr;
    }
    hr = o1->lpVtbl->DuplicateOutput(o1, (IUnknown *)g_device, &g_dup);
    o1->lpVtbl->Release(o1);
    if (FAILED(hr)) {
        set_hr(hr);
        set_stage("DuplicateOutput");
        return hr;
    }
    DXGI_OUTDUPL_DESC dd;
    memset(&dd, 0, sizeof(dd));
    g_dup->lpVtbl->GetDesc(g_dup, &dd);
    g_w = dd.ModeDesc.Width;
    g_h = dd.ModeDesc.Height;
    return S_OK;
}

static HRESULT create_staging(void) {
    D3D11_TEXTURE2D_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.Width = g_w;
    desc.Height = g_h;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    HRESULT hr = g_device->lpVtbl->CreateTexture2D(g_device, &desc, NULL, &g_staging);
    if (FAILED(hr)) {
        set_hr(hr);
        set_stage("CreateTexture2D staging");
        return hr;
    }
    return S_OK;
}

static HRESULT recreate_dup(void) {
    release_dup();
    release_output();
    HRESULT hr = create_duplication();
    if (SUCCEEDED(hr)) hr = create_staging();
    if (FAILED(hr)) {
        release_device_tree();
        hr = create_device_tree();
        if (SUCCEEDED(hr)) hr = create_duplication();
        if (SUCCEEDED(hr)) hr = create_staging();
    }
    return hr;
}

static int ensure_ready(void) {
    if (g_device && g_dup && g_staging) return 0;
    if (!g_device) {
        HRESULT hr = create_device_tree();
        if (FAILED(hr)) return -1;
    }
    if (!g_dup) {
        HRESULT hr = recreate_dup();
        if (FAILED(hr)) return -1;
    }
    return 0;
}

static HWND g_ov = NULL;
static HANDLE g_ov_thread = NULL;
static DWORD g_ov_tid = 0;
static volatile LONG g_ov_frame = 0;
static volatile LONG g_ov_ready = 0;

static LRESULT CALLBACK ov_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_TIMER:
        InterlockedIncrement(&g_ov_frame);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        HBRUSH bg = CreateSolidBrush(RGB(0x0E, 0x0A, 0x0B));
        FillRect(dc, &rc, bg);
        DeleteObject(bg);
        LONG n = InterlockedCompareExchange(&g_ov_frame, 0, 0);
        for (int i = 0; i < 8; i++) {
            COLORREF c = RGB((n * 3 + i * 32) & 0xFF, (200 - i * 20) & 0xFF, (n + i * 47) & 0xFF);
            HBRUSH b = CreateSolidBrush(c);
            RECT band = {0, 40 + i * 28, rc.right, 62 + i * 28};
            FillRect(dc, &band, b);
            DeleteObject(b);
        }
        LONG x = (n * 9) % 340;
        LONG y = (n * 5) % 180;
        HBRUSH fg = CreateSolidBrush(RGB(0xF9, 0x72, 0x6E));
        RECT box = {20 + x, 30 + y, 90 + x, 86 + y};
        FillRect(dc, &box, fg);
        DeleteObject(fg);
        wchar_t txt[128];
        wsprintfW(txt, L"BLOOP P1 OVERLAY n=%d", (int)n + 1);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(0xF3, 0xE3, 0xE0));
        TextOutW(dc, 12, 10, txt, (int)wcslen(txt));
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

static DWORD WINAPI ov_thread(LPVOID param) {
    (void)param;
    HINSTANCE hinst = GetModuleHandleW(NULL);
    WNDCLASSW wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = ov_wnd_proc;
    wc.hInstance = hinst;
    wc.lpszClassName = L"BloopCapOverlay";
    if (!RegisterClassW(&wc)) return 1;
    g_ov = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, wc.lpszClassName, L"Bloop P1 capture overlay",
                           WS_POPUP | WS_VISIBLE, 60, 60, 460, 320, NULL, NULL, hinst, NULL);
    if (!g_ov) return 2;
    SetTimer(g_ov, 1, 16, NULL);
    InterlockedExchange(&g_ov_ready, 1);
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    g_ov = NULL;
    return 0;
}

static int overlay_stop_internal(void) {
    if (!g_ov_thread) return 0;
    if (g_ov) PostMessageW(g_ov, WM_CLOSE, 0, 0);
    DWORD r = WaitForSingleObject(g_ov_thread, 3000);
    CloseHandle(g_ov_thread);
    g_ov_thread = NULL;
    g_ov = NULL;
    InterlockedExchange(&g_ov_ready, 0);
    return r == WAIT_OBJECT_0 ? 0 : -1;
}

int bloop_cap_open(int monitor) {
    if (monitor < 0) monitor = 0;
    g_monitor_index = monitor;
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (hr == S_OK || hr == S_FALSE) {
        g_com_inited = 1;
    } else if (hr != RPC_E_CHANGED_MODE) {
        set_hr(hr);
        set_stage("CoInitializeEx");
        return -1;
    }
    QueryPerformanceFrequency(&g_qpf);
    if (ensure_ready() != 0) {
        set_stage(g_stage);
        return -1;
    }
    set_stage("open_ok");
    return 0;
}

int bloop_cap_close(void) {
    overlay_stop_internal();
    release_device_tree();
    if (g_com_inited) {
        CoUninitialize();
        g_com_inited = 0;
    }
    set_stage("closed");
    return 0;
}

int bloop_cap_next(int timeout_ms, unsigned char *out, size_t cap, BloopCapMeta *meta) {
    BloopCapMeta local;
    memset(&local, 0, sizeof(local));
    BloopCapMeta *m = meta ? meta : &local;
    memset(m, 0, sizeof(*m));
    m->width = g_w;
    m->height = g_h;
    if (timeout_ms < 0) timeout_ms = 0;
    if (ensure_ready() != 0) {
        m->status = 9;
        return -1;
    }
    m->width = g_w;
    m->height = g_h;
    size_t need = (size_t)g_w * (size_t)g_h * 4u;
    if (!out || cap < need) {
        set_stage("buffer_too_small");
        m->status = 3;
        return -3;
    }
    DXGI_OUTDUPL_FRAME_INFO fi;
    memset(&fi, 0, sizeof(fi));
    IDXGIResource *res = NULL;
    HRESULT hr = g_dup->lpVtbl->AcquireNextFrame(g_dup, (UINT)timeout_ms, &fi, &res);
    if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
        InterlockedIncrement64(&g_timeouts);
        m->status = 0;
        return 0;
    }
    if (hr == DXGI_ERROR_ACCESS_LOST || hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET ||
        hr == DXGI_ERROR_INVALID_CALL) {
        InterlockedIncrement(&g_access_lost);
        set_hr(hr);
        set_stage("access_lost_recreate");
        HRESULT hr2 = recreate_dup();
        if (FAILED(hr2)) {
            set_stage("access_lost_recreate_failed");
            m->status = 9;
            return -1;
        }
        InterlockedIncrement(&g_recreates);
        set_stage("access_lost_recreated");
        m->width = g_w;
        m->height = g_h;
        m->status = 2;
        m->frame_no = (unsigned long long)InterlockedCompareExchange64(&g_frames, 0, 0);
        QueryPerformanceCounter((LARGE_INTEGER *)&m->qpc);
        return 2;
    }
    if (FAILED(hr)) {
        set_hr(hr);
        set_stage("AcquireNextFrame");
        m->status = 9;
        return -1;
    }
    m->frame_qpc = fi.LastPresentTime.QuadPart;
    if (!res) {
        g_dup->lpVtbl->ReleaseFrame(g_dup);
        m->status = 0;
        return 0;
    }
    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);
    ID3D11Texture2D *tex = NULL;
    hr = res->lpVtbl->QueryInterface(res, &IID_ID3D11Texture2D, (void **)&tex);
    if (SUCCEEDED(hr) && tex) {
        D3D11_BOX box;
        box.left = 0;
        box.top = 0;
        box.front = 0;
        box.right = g_w;
        box.bottom = g_h;
        box.back = 1;
        g_ctx->lpVtbl->CopySubresourceRegion(g_ctx, (ID3D11Resource *)g_staging, 0, 0, 0, 0,
                                             (ID3D11Resource *)tex, 0, &box);
        tex->lpVtbl->Release(tex);
    }
    res->lpVtbl->Release(res);
    g_dup->lpVtbl->ReleaseFrame(g_dup);
    if (FAILED(hr)) {
        set_hr(hr);
        set_stage("QI frame texture");
        m->status = 9;
        return -1;
    }
    D3D11_MAPPED_SUBRESOURCE mapped;
    memset(&mapped, 0, sizeof(mapped));
    hr = g_ctx->lpVtbl->Map(g_ctx, (ID3D11Resource *)g_staging, 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) {
        set_hr(hr);
        set_stage("Map staging");
        m->status = 9;
        return -1;
    }
    m->pitch = mapped.RowPitch;
    unsigned char *dst = out;
    unsigned char *src = (unsigned char *)mapped.pData;
    size_t row_bytes = (size_t)g_w * 4u;
    for (unsigned int y = 0; y < g_h; y++) {
        memcpy(dst + (size_t)y * row_bytes, src + (size_t)y * mapped.RowPitch, row_bytes);
    }
    g_ctx->lpVtbl->Unmap(g_ctx, (ID3D11Resource *)g_staging, 0);
    QueryPerformanceCounter(&t1);
    m->staging_qpc = t1.QuadPart - t0.QuadPart;
    if (g_qpf.QuadPart > 0) {
        m->staging_ms100 = (unsigned int)((m->staging_qpc * 100000LL) / g_qpf.QuadPart);
    }
    m->qpc = t1.QuadPart;
    m->frame_no = (unsigned long long)InterlockedIncrement64(&g_frames);
    m->status = 1;
    set_stage("frame_ok");
    return 1;
}

int bloop_cap_force_recreate(void) {
    if (!g_device) {
        set_stage("force_recreate_no_device");
        return -1;
    }
    set_stage("force_recreate");
    HRESULT hr = recreate_dup();
    if (FAILED(hr)) {
        set_stage("force_recreate_failed");
        return -1;
    }
    InterlockedIncrement(&g_recreates);
    set_stage("force_recreated");
    return 0;
}

int bloop_cap_last_hr(void) {
    return (int)InterlockedCompareExchange(&g_last_hr, 0, 0);
}

int bloop_cap_probe_size(char *buf, size_t cap) {
    if (!buf || cap == 0) return -1;
    buf[0] = '\0';
    IDXGIFactory1 *fac = NULL;
    IDXGIAdapter1 *ad = NULL;
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&fac)) || !fac) return -1;
    int rc = -1;
    if (SUCCEEDED(fac->lpVtbl->EnumAdapters1(fac, 0, &ad)) && ad) {
        int fb_w = 0, fb_h = 0;
        for (UINT i = 0; i < 8 && rc < 0; i++) {
            IDXGIOutput *out = NULL;
            if (FAILED(ad->lpVtbl->EnumOutputs(ad, i, &out)) || !out) break;
            DXGI_OUTPUT_DESC od;
            memset(&od, 0, sizeof(od));
            if (SUCCEEDED(out->lpVtbl->GetDesc(out, &od)) && od.AttachedToDesktop) {
                int w = (int)(od.DesktopCoordinates.right - od.DesktopCoordinates.left);
                int h = (int)(od.DesktopCoordinates.bottom - od.DesktopCoordinates.top);
                if (w > 0 && h > 0) {
                    if (fb_w == 0) { fb_w = w; fb_h = h; }
                    if (od.DesktopCoordinates.left <= 0 && od.DesktopCoordinates.top <= 0 &&
                        od.DesktopCoordinates.right > 0 && od.DesktopCoordinates.bottom > 0) {
                        rc = snprintf(buf, cap, "%dx%d", w, h);
                    }
                }
            }
            out->lpVtbl->Release(out);
        }
        if (rc < 0 && fb_w > 0) rc = snprintf(buf, cap, "%dx%d", fb_w, fb_h);
        ad->lpVtbl->Release(ad);
    }
    fac->lpVtbl->Release(fac);
    return rc > 0 ? rc : -1;
}

int bloop_cap_width(void) {
    return (int)g_w;
}

int bloop_cap_height(void) {
    return (int)g_h;
}

int bloop_cap_recreates(void) {
    return (int)InterlockedCompareExchange(&g_recreates, 0, 0);
}

int bloop_cap_access_lost(void) {
    return (int)InterlockedCompareExchange(&g_access_lost, 0, 0);
}

long long bloop_cap_frames(void) {
    return InterlockedCompareExchange64(&g_frames, 0, 0);
}

long long bloop_cap_timeouts(void) {
    return InterlockedCompareExchange64(&g_timeouts, 0, 0);
}

long long bloop_cap_qpc_freq(void) {
    return g_qpf.QuadPart;
}

long long bloop_cap_qpc_now(void) {
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    return q.QuadPart;
}

int bloop_cap_stage(unsigned char *buf, size_t cap) {
    if (!buf || cap == 0) return -1;
    size_t n = strlen(g_stage);
    if (n >= cap) n = cap - 1;
    memcpy(buf, g_stage, n);
    if (n < cap) buf[n] = '\0';
    return (int)n;
}

int bloop_cap_monitor_name(unsigned char *buf, size_t cap) {
    if (!buf || cap == 0) return -1;
    size_t n = strlen(g_monitor_name);
    if (n >= cap) n = cap - 1;
    memcpy(buf, g_monitor_name, n);
    if (n < cap) buf[n] = '\0';
    return (int)n;
}

int bloop_cap_overlay_start(void) {
    if (g_ov_thread) return 0;
    InterlockedExchange(&g_ov_ready, 0);
    g_ov_thread = CreateThread(NULL, 0, ov_thread, NULL, 0, &g_ov_tid);
    if (!g_ov_thread) {
        set_hr((HRESULT)GetLastError());
        set_stage("overlay_CreateThread");
        return -1;
    }
    for (int i = 0; i < 200; i++) {
        if (InterlockedCompareExchange(&g_ov_ready, 1, 1) == 1) break;
        DWORD wc = 0;
        if (GetExitCodeThread(g_ov_thread, &wc) && wc != STILL_ACTIVE) break;
        Sleep(10);
    }
    if (InterlockedCompareExchange(&g_ov_ready, 1, 1) != 1) {
        set_stage("overlay_timeout");
        return -2;
    }
    return 0;
}

int bloop_cap_overlay_stop(void) {
    return overlay_stop_internal();
}




