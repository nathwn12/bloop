#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

// Pure-C PNG writer (RGBA, zlib stored blocks) so headless captures need no
// external imaging library or C++ runtime.

static uint32_t crc32_buf(const unsigned char *data, size_t n) {
    static uint32_t table[256];
    static int ready = 0;
    if (!ready) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        ready = 1;
    }
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) c = table[(c ^ data[i]) & 0xFFu] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static void put_be32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v;
}

static void png_chunk(FILE *f, const char *type, const unsigned char *data, size_t n) {
    unsigned char head[8], tail[4];
    put_be32(head, (uint32_t)n);
    memcpy(head + 4, type, 4);
    fwrite(head, 1, 8, f);
    if (n) fwrite(data, 1, n, f);
    uint32_t crc = crc32_buf(head + 4, 4);
    if (n) crc = crc32_buf(data, n) ^ 0u;
    // CRC covers type + data in one stream.
    unsigned char *buf = (unsigned char *)malloc(n + 4);
    if (buf) {
        memcpy(buf, type, 4);
        if (n) memcpy(buf + 4, data, n);
        put_be32(tail, crc32_buf(buf, n + 4));
        free(buf);
    } else {
        put_be32(tail, crc);
    }
    fwrite(tail, 1, 4, f);
}

static int png_write(const wchar_t *path, int w, int h, const unsigned char *bgra, int stride) {
    if (!path || !bgra || w <= 0 || h <= 0 || stride < w * 4) return 0;
    size_t row = 1u + (size_t)w * 4u, raw_size = row * (size_t)h;
    unsigned char *raw = (unsigned char *)malloc(raw_size);
    if (!raw) return 0;
    for (int y = 0; y < h; ++y) {
        unsigned char *dst = raw + (size_t)y * row;
        const unsigned char *src = bgra + (size_t)y * (size_t)stride;
        *dst++ = 0; // PNG filter None
        for (int x = 0; x < w; ++x) {
            dst[x * 4 + 0] = src[x * 4 + 2];
            dst[x * 4 + 1] = src[x * 4 + 1];
            dst[x * 4 + 2] = src[x * 4 + 0];
            dst[x * 4 + 3] = 255;
        }
    }
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < raw_size; ++i) { a = (a + raw[i]) % 65521u; b = (b + a) % 65521u; }
    uint32_t adler = (b << 16) | a;
    size_t blocks = (raw_size + 65534u) / 65535u;
    size_t zsize = 2u + blocks * 5u + raw_size + 4u;
    unsigned char *z = (unsigned char *)malloc(zsize);
    if (!z) { free(raw); return 0; }
    size_t zp = 0;
    z[zp++] = 0x78; z[zp++] = 0x01;
    size_t off = 0;
    while (off < raw_size) {
        size_t n = raw_size - off;
        if (n > 65535u) n = 65535u;
        int last = (off + n == raw_size);
        z[zp++] = (unsigned char)(last ? 1 : 0);
        z[zp++] = (unsigned char)(n & 0xFFu);
        z[zp++] = (unsigned char)(n >> 8);
        z[zp++] = (unsigned char)((~n) & 0xFFu);
        z[zp++] = (unsigned char)((~n) >> 8);
        memcpy(z + zp, raw + off, n);
        zp += n;
        off += n;
    }
    put_be32(z + zp, adler); zp += 4;
    FILE *f = _wfopen(path, L"wb");
    int ok = 0;
    if (f) {
        static const unsigned char sig[8] = {137,80,78,71,13,10,26,10};
        unsigned char ihdr[13];
        put_be32(ihdr, (uint32_t)w);
        put_be32(ihdr + 4, (uint32_t)h);
        ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
        fwrite(sig, 1, 8, f);
        png_chunk(f, "IHDR", ihdr, 13);
        png_chunk(f, "IDAT", z, zp);
        png_chunk(f, "IEND", NULL, 0);
        ok = ferror(f) == 0;
        fclose(f);
    }
    free(z); free(raw);
    return ok;
}

static int capture_impl(uint64_t hwnd, const wchar_t *path, int want_w, int want_h) {
    HWND w = (HWND)(uintptr_t)hwnd;
    if (!w || !IsWindow(w) || !path || !*path) return 0;
    RECT wr, cr;
    if (!GetWindowRect(w, &wr) || !GetClientRect(w, &cr)) return 0;
    int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
    int cw = cr.right - cr.left, ch = cr.bottom - cr.top;
    if (ww <= 0 || wh <= 0 || cw <= 0 || ch <= 0) return 0;
    // PrintWindow on the offscreen DWM window places the client surface at
    // (0,0) of the captured frame; WS_THICKFRAME adds an invisible resize
    // gutter on the right/bottom. Always crop to exact client bounds.
    int ox = 0, oy = 0;
    if (cw > ww) cw = ww;
    if (ch > wh) ch = wh;
    if (want_w > 0 && cw > want_w) cw = want_w;
    if (want_h > 0 && ch > want_h) ch = want_h;
    HDC screen = GetDC(NULL);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = ww;
    bi.bmiHeader.biHeight = -wh;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    HBITMAP dib = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    BOOL ok = FALSE;
    if (dib && bits) {
        HGDIOBJ old = SelectObject(mem, dib);
        ok = PrintWindow(w, mem, PW_RENDERFULLCONTENT);
        if (!ok) ok = PrintWindow(w, mem, 0);
        SelectObject(mem, old);
    }
    ReleaseDC(NULL, screen);
    int result = 0;
    if (ok && bits) {
        const unsigned char *base = (const unsigned char *)bits + (size_t)oy * (size_t)ww * 4u + (size_t)ox * 4u;
        result = png_write(path, cw, ch, base, ww * 4);
    }
    if (dib) DeleteObject(dib);
    DeleteDC(mem);
    return result;
}

int bloop_capture_png(uint64_t hwnd, const wchar_t *path) {
    return capture_impl(hwnd, path, 0, 0);
}

int bloop_shot_prepare(uint64_t hwnd) {
    extern int bloop_caption_no_center(uint64_t hwnd, int height, int buttons, int menus);
    extern int bloop_chrome(uint64_t hwnd);
    HWND w = (HWND)(uintptr_t)hwnd;
    if (!w || !IsWindow(w)) return 0;
    if (bloop_caption_no_center((uint64_t)(uintptr_t)w, 36, 138, 1) == 0) return 0;
    if (bloop_chrome((uint64_t)(uintptr_t)w) == 0) return 0;
    SetWindowPos(w, NULL, -9000, -9000, 456, 659,
                 SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW);
    ShowWindow(w, SW_SHOWNA);
    UpdateWindow(w);
    Sleep(200);
    return 1;
}

int bloop_shot_main(uint64_t hwnd, const wchar_t *dir, int setup) {
    if (!dir || !*dir || bloop_shot_prepare(hwnd) == 0) return 0;
    wchar_t path[MAX_PATH];
    if (swprintf(path, MAX_PATH, L"%ls\\%ls", dir, setup ? L"setup.png" : L"screenshot.png") < 0) return 0;
    Sleep(150);
    return capture_impl(hwnd, path, 440, 620);
}
