/* Bloop Blood P5 (B3): WASAPI capture helper behind Blood extern service.
   Blood owns QpcEpoch/ring/WAV/harness; this file owns COM apartments,
   event-driven capture threads and per-source packet rings (AUDIO-DESIGN
   sections 1-3). All PCM leaves this file as s16le interleaved at the
   stream mix rate/channels; Blood resamples/encodes later (B2 packet API).
   Process loopback: ActivateAudioInterfaceAsync + hand-rolled completion
   handler advertising IAgileObject (free-threaded-marshaler delegation
   returned E_ILLEGAL_METHOD_CALL 0x8000000E at the Activate call here).
   VAD client GetMixFormat is E_NOTIMPL pre/post init on this build, so the
   format is borrowed from the default render endpoint; Initialize needs
   AUDCLNT_STREAMFLAGS_LOOPBACK (else AUDCLNT_E_INVALID_STREAM_FLAG).
   PROPVARIANT blob is heap-allocated and intentionally never cleared/freed
   (bounded leak, once per activation): clearing it frees memory the OS may
   still read (0xC0000374 observed in W4 probe when dropped). See BLOOD-P5.md.
   No output-device rendering: tone function disabled per audio-safety law. */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define INITGUID
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <objbase.h>
#include <tlhelp32.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

#define KIND_MIC 0
#define KIND_DESKTOP 1
#define KIND_PROCESS 2
#define KIND_TRACKED 3
#define MAX_HANDLES 8
#define RING_CAP 1024
#define TRAILER_BYTES 40

typedef struct Packet {
    BYTE *pcm; UINT32 frames; UINT32 pcm_bytes;
    UINT64 devpos; LONGLONG qpcpos; UINT32 flags;
} Packet;

typedef struct AudioHandle {
    int used; int kind; DWORD pid;
    HANDLE thread; HANDLE stop_ev; HANDLE init_ev;
    HANDLE wake_ev; HANDLE stream_ev;
    volatile LONG init_done; HRESULT init_hr;
    UINT32 rate; UINT16 channels; UINT16 bits; UINT16 valid_bits;
    UINT16 tag; int is_float;
    CRITICAL_SECTION lock;
    Packet *ring[RING_CAP]; int head; int tail; int count;
    volatile LONG dropped;
} AudioHandle;

static AudioHandle g_handles[MAX_HANDLES];
static volatile LONG g_last_hr = 0;
static volatile LONG g_stage = 0;
static volatile LONG g_dbg[6]; /* mix_hr, rate, ch, bits, tag, init_hr (process branch) */ /* 1 activate-call 2 timeout 3 getresult-call 4 act_hr 5 qi 6 marshaler 7 readmix 8 mixfmt 9 init 10 getsvc */
static volatile LONG g_discord_matched = 0;
static volatile LONG g_discord_roots = 0;
static const IID IID_Handler = {0x41D949AB, 0x9862, 0x444A, {0x80, 0xF6, 0xC2, 0x61, 0x33, 0x4D, 0xA5, 0xEB}};
static const IID kIID_IAgileObject = {0x94EA2B94, 0xE9CC, 0x49E0, {0xC0, 0xFF, 0xEE, 0x64, 0xCA, 0x8F, 0x5B, 0x90}};
/* local GUID defs: headers only extern-declare these and uuid.lib is not
   resolved by the Blood link, so define exact SDK values here. */
static const GUID kCLSID_MMDeviceEnumerator = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
static const IID kIID_IMMDeviceEnumerator = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
static const IID kIID_IAudioClient = {0x1CB9AD4C, 0xDBFA, 0x4C32, {0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2}};
static const IID kIID_IAudioCaptureClient = {0xC8ADBD64, 0xE71E, 0x48A0, {0xA4, 0xDE, 0x18, 0x5C, 0x39, 0x5C, 0xD3, 0x17}};
static const IID kIID_IAudioRenderClient = {0xF294ACFC, 0x3146, 0x4483, {0xA7, 0xBF, 0xAD, 0xDC, 0xA7, 0xC2, 0x60, 0xE2}};

static void set_hr(HRESULT hr) { InterlockedExchange(&g_last_hr, (LONG)hr); }

/* ---------- sample conversion to s16le ---------- */
static short clamp16(double v) {
    if (v > 32767.0) return 32767;
    if (v < -32768.0) return -32768;
    return (short)(v + (v >= 0 ? 0.5 : -0.5));
}
static int convert_to_s16(AudioHandle *h, const BYTE *src, UINT32 frames,
                          BYTE *dst, UINT32 cap) {
    UINT32 ch = h->channels, bytes_per = 0, need = frames * ch * 2;
    if (need > cap) return -1;
    if (h->is_float && h->bits == 32) bytes_per = 4;
    else if (h->is_float && h->bits == 64) bytes_per = 8;
    else bytes_per = (h->bits + 7) / 8;
    for (UINT32 i = 0; i < frames * ch; i++) {
        short s = 0;
        if (h->is_float && h->bits == 32) {
            float f; memcpy(&f, src + i * 4, 4); s = clamp16((double)f * 32768.0);
        } else if (h->is_float && h->bits == 64) {
            double d; memcpy(&d, src + i * 8, 8); s = clamp16(d * 32768.0);
        } else if (bytes_per == 2) {
            short v; memcpy(&v, src + i * 2, 2); s = v;
        } else if (bytes_per == 4) {
            int v; memcpy(&v, src + i * 4, 4); s = (short)(v >> 16);
        } else if (bytes_per == 1) {
            s = (short)(((int)src[i] - 128) << 8);
        } else if (bytes_per == 3) {
            int v = src[i*3] | (src[i*3+1] << 8) | ((int)src[i*3+2] << 16);
            if (v & 0x800000) v -= 0x1000000;
            s = (short)(v >> 8);
        }
        memcpy(dst + i * 2, &s, 2);
    }
    return (int)need;
}

/* ---------- ring ---------- */
static void ring_push(AudioHandle *h, Packet *p) {
    EnterCriticalSection(&h->lock);
    if (h->count >= RING_CAP) {
        InterlockedIncrement(&h->dropped);
        free(p->pcm); free(p);
    } else {
        h->ring[h->tail] = p; h->tail = (h->tail + 1) % RING_CAP; h->count++;
        SetEvent(h->wake_ev);
    }
    LeaveCriticalSection(&h->lock);
}
static Packet *ring_pop(AudioHandle *h) {
    Packet *p = NULL;
    EnterCriticalSection(&h->lock);
    if (h->count > 0) {
        p = h->ring[h->head]; h->head = (h->head + 1) % RING_CAP; h->count--;
        if (h->count == 0) ResetEvent(h->wake_ev);
    }
    LeaveCriticalSection(&h->lock);
    return p;
}

/* ---------- mix format ---------- */
static HRESULT parse_mix_fields(AudioHandle *h, WAVEFORMATEX *f) {
    h->rate = f->nSamplesPerSec; h->channels = (UINT16)f->nChannels;
    h->bits = f->wBitsPerSample; h->tag = f->wFormatTag; h->valid_bits = 0;
    h->is_float = 0;
    if (f->wFormatTag == 0xFFFE && f->cbSize >= 22) {
        WAVEFORMATEXTENSIBLE *e = (WAVEFORMATEXTENSIBLE *)f;
        h->valid_bits = e->Samples.wValidBitsPerSample;
        static const GUID KSDATAFORMAT_SUBTYPE_PCM_V = {0x00000001, 0x0000, 0x0010, {0x80,0x00,0x00,0xAA,0x00,0x38,0x9B,0x71}};
        static const GUID KSDATAFORMAT_SUBTYPE_IEEE_FLOAT_V = {0x00000003, 0x0000, 0x0010, {0x80,0x00,0x00,0xAA,0x00,0x38,0x9B,0x71}};
        if (IsEqualGUID(&e->SubFormat, &KSDATAFORMAT_SUBTYPE_IEEE_FLOAT_V)) h->is_float = 1;
        else if (!IsEqualGUID(&e->SubFormat, &KSDATAFORMAT_SUBTYPE_PCM_V)) { return AUDCLNT_E_UNSUPPORTED_FORMAT; }
        if (h->bits == 0 && h->valid_bits) h->bits = h->valid_bits;
        if (h->is_float && h->bits == 0) h->bits = 32;
    } else if (f->wFormatTag == 3) h->is_float = 1;
    else if (f->wFormatTag != 1) { return AUDCLNT_E_UNSUPPORTED_FORMAT; }
    return S_OK;
}
static HRESULT read_mix(IAudioClient *c, AudioHandle *h) {
    WAVEFORMATEX *f = NULL;
    HRESULT hr = c->lpVtbl->GetMixFormat(c, &f);
    if (FAILED(hr) || !f) return FAILED(hr) ? hr : E_FAIL;
    HRESULT pr = parse_mix_fields(h, f);
    CoTaskMemFree(f);
    return pr;
}

/* ---------- process-loopback activation handler ---------- */
typedef struct Handler {
    IActivateAudioInterfaceCompletionHandlerVtbl *lpVtbl;
    volatile LONG ref; IUnknown *marshaler;
    HANDLE done_ev; IActivateAudioInterfaceAsyncOperation *op;
} Handler;
static HRESULT STDMETHODCALLTYPE h_qi(IActivateAudioInterfaceCompletionHandler *t, REFIID riid, void **ppv) {
    Handler *h = (Handler *)t;
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_Handler) || IsEqualIID(riid, &kIID_IAgileObject)) {
        InterlockedIncrement(&h->ref); *ppv = (void *)h; return S_OK;
    }
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE h_addref(IActivateAudioInterfaceCompletionHandler *t) {
    Handler *h = (Handler *)t;
    if (h->marshaler) return h->marshaler->lpVtbl->AddRef(h->marshaler);
    return (ULONG)InterlockedIncrement(&h->ref);
}
static ULONG STDMETHODCALLTYPE h_release(IActivateAudioInterfaceCompletionHandler *t) {
    Handler *h = (Handler *)t;
    if (h->marshaler) return h->marshaler->lpVtbl->Release(h->marshaler);
    return (ULONG)InterlockedDecrement(&h->ref);
}
static HRESULT STDMETHODCALLTYPE h_done(IActivateAudioInterfaceCompletionHandler *t, IActivateAudioInterfaceAsyncOperation *op) {
    Handler *h = (Handler *)t;
    h->op = op;
    if (op) op->lpVtbl->AddRef(op);
    SetEvent(h->done_ev);
    return S_OK;
}
static IActivateAudioInterfaceCompletionHandlerVtbl g_handler_vtbl = { h_qi, h_addref, h_release, h_done };

static HRESULT activate_process_loopback(DWORD pid, IAudioClient **out) {
    *out = NULL;
    Handler *h = (Handler *)calloc(1, sizeof(Handler));
    if (!h) return E_OUTOFMEMORY;
    h->lpVtbl = &g_handler_vtbl; h->ref = 1;
    h->done_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
    HRESULT hr = S_OK; /* agile handler via IAgileObject; no marshaler */
    AUDIOCLIENT_ACTIVATION_PARAMS *params = (AUDIOCLIENT_ACTIVATION_PARAMS *)calloc(1, sizeof(*params));
    PROPVARIANT *pv = (PROPVARIANT *)calloc(1, sizeof(PROPVARIANT));
    if (!params || !pv) { CloseHandle(h->done_ev); free(h); return E_OUTOFMEMORY; }
    params->ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    params->ProcessLoopbackParams.TargetProcessId = pid;
    params->ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
    pv->vt = VT_BLOB;
    pv->blob.cbSize = (ULONG)sizeof(*params);
    pv->blob.pBlobData = (BYTE *)params;
    IActivateAudioInterfaceAsyncOperation *op = NULL;
    hr = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, &kIID_IAudioClient, pv, (IActivateAudioInterfaceCompletionHandler *)h, &op);
    /* pv + params intentionally leaked (see file header), never PropVariantClear. */
    if (FAILED(hr)) { InterlockedExchange(&g_stage, 1); CloseHandle(h->done_ev); free(h); return hr; }
    if (op) op->lpVtbl->Release(op);
    DWORD w = WaitForSingleObject(h->done_ev, 5000);
    if (w != WAIT_OBJECT_0) {
        InterlockedExchange(&g_stage, 2);
        /* handler + event intentionally leaked: a late callback may still
           touch them through the free-threaded marshaler (bounded, once
           per activation, same class as the PROPVARIANT leak). */
        return WAIT_TIMEOUT;
    }
    HRESULT act_hr = E_FAIL; IUnknown *unk = NULL;
    hr = h->op->lpVtbl->GetActivateResult(h->op, &act_hr, &unk);
    IActivateAudioInterfaceAsyncOperation *saved = h->op;
    /* handler intentionally leaked; see timeout path above. */
    (void)0;
    if (FAILED(hr)) { InterlockedExchange(&g_stage, 3); if (saved) saved->lpVtbl->Release(saved); return hr; }
    if (FAILED(act_hr)) { InterlockedExchange(&g_stage, 4); if (unk) unk->lpVtbl->Release(unk); if (saved) saved->lpVtbl->Release(saved); return act_hr; }
    hr = unk->lpVtbl->QueryInterface(unk, &kIID_IAudioClient, (void **)out);
    if (FAILED(hr)) InterlockedExchange(&g_stage, 5);
    unk->lpVtbl->Release(unk);
    if (saved) saved->lpVtbl->Release(saved);
    return hr;
}

static HRESULT open_device_client(AudioHandle *h, IAudioClient **out) {
    *out = NULL;
    IMMDeviceEnumerator *en = NULL;
    HRESULT hr = CoCreateInstance(&kCLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &kIID_IMMDeviceEnumerator, (void **)&en);
    if (FAILED(hr)) return hr;
    IMMDevice *dev = NULL;
    if (h->kind == KIND_MIC)
        hr = en->lpVtbl->GetDefaultAudioEndpoint(en, eCapture, eCommunications, &dev);
    else
        hr = en->lpVtbl->GetDefaultAudioEndpoint(en, eRender, eMultimedia, &dev);
    en->lpVtbl->Release(en);
    if (FAILED(hr)) return hr;
    hr = dev->lpVtbl->Activate(dev, &kIID_IAudioClient, CLSCTX_ALL, NULL, (void **)out);
    dev->lpVtbl->Release(dev);
    return hr;
}

static DWORD WINAPI capture_thread(LPVOID param) {
    AudioHandle *h = (AudioHandle *)param;
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) { h->init_hr = hr; InterlockedExchange(&h->init_done, 1); SetEvent(h->init_ev); return 1; }
    IAudioClient *client = NULL;
    if (h->kind == KIND_PROCESS || h->kind == KIND_TRACKED) hr = activate_process_loopback(h->pid, &client);
    else hr = open_device_client(h, &client);
    DWORD flags_stream = AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
    if (SUCCEEDED(hr) && h->kind == KIND_DESKTOP) flags_stream |= AUDCLNT_STREAMFLAGS_LOOPBACK;
    if (SUCCEEDED(hr) && h->kind == KIND_TRACKED) {
        // Keep the same format across process launches and output device changes.
        WAVEFORMATEX fmt = {WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
        DWORD flags = AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                      AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        hr = client->lpVtbl->Initialize(client, AUDCLNT_SHAREMODE_SHARED, flags, 0, 0, &fmt, NULL);
        if (SUCCEEDED(hr)) hr = parse_mix_fields(h, &fmt);
    } else if (SUCCEEDED(hr) && h->kind == KIND_PROCESS) {
        DWORD pflags = AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
        WAVEFORMATEX *mix = NULL;
        HRESULT hr2 = client->lpVtbl->GetMixFormat(client, &mix);
        InterlockedExchange(&g_dbg[0], (LONG)hr2);
        if (SUCCEEDED(hr2) && mix) {
            InterlockedExchange(&g_dbg[1], (LONG)mix->nSamplesPerSec);
            InterlockedExchange(&g_dbg[2], (LONG)mix->nChannels);
            InterlockedExchange(&g_dbg[3], (LONG)mix->wBitsPerSample);
            InterlockedExchange(&g_dbg[4], (LONG)mix->wFormatTag);
            hr = client->lpVtbl->Initialize(client, AUDCLNT_SHAREMODE_SHARED, pflags, 0, 0, mix, NULL);
            if (FAILED(hr)) {
                InterlockedExchange(&g_stage, 9);
                InterlockedExchange(&g_dbg[5], (LONG)hr);
                hr = client->lpVtbl->Initialize(client, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 0, 0, mix, NULL);
                if (SUCCEEDED(hr)) InterlockedExchange(&g_stage, 0);
                else InterlockedExchange(&g_dbg[5], (LONG)hr);
            }
            if (SUCCEEDED(hr)) parse_mix_fields(h, mix);
            CoTaskMemFree(mix);
        } else {
            /* VAD client GetMixFormat is E_NOTIMPL pre-init on this build:
               borrow the default render endpoint mix format instead. */
            AudioHandle tmp; memset(&tmp, 0, sizeof(tmp)); tmp.kind = KIND_DESKTOP;
            IAudioClient *rc = NULL;
            HRESULT hr4 = open_device_client(&tmp, &rc);
            WAVEFORMATEX *mix2 = NULL;
            if (SUCCEEDED(hr4)) hr4 = rc->lpVtbl->GetMixFormat(rc, &mix2);
            if (SUCCEEDED(hr4) && mix2) {
                InterlockedExchange(&g_dbg[1], (LONG)mix2->nSamplesPerSec);
                InterlockedExchange(&g_dbg[2], (LONG)mix2->nChannels);
                InterlockedExchange(&g_dbg[3], (LONG)mix2->wBitsPerSample);
                InterlockedExchange(&g_dbg[4], (LONG)mix2->wFormatTag);
                hr = client->lpVtbl->Initialize(client, AUDCLNT_SHAREMODE_SHARED, pflags, 0, 0, mix2, NULL);
                if (FAILED(hr)) {
                    InterlockedExchange(&g_stage, 9);
                    InterlockedExchange(&g_dbg[5], (LONG)hr);
                    hr = client->lpVtbl->Initialize(client, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 0, 0, mix2, NULL);
                    if (SUCCEEDED(hr)) InterlockedExchange(&g_stage, 0);
                    else InterlockedExchange(&g_dbg[5], (LONG)hr);
                }
                if (SUCCEEDED(hr)) parse_mix_fields(h, mix2);
                CoTaskMemFree(mix2);
            } else {
                hr = FAILED(hr2) ? hr2 : E_FAIL;
                InterlockedExchange(&g_stage, 8);
                InterlockedExchange(&g_dbg[5], (LONG)hr);
            }
            if (rc) rc->lpVtbl->Release(rc);
        }
        if (SUCCEEDED(hr)) {
            HRESULT hr3 = read_mix(client, h);
            if (FAILED(hr3)) InterlockedExchange(&g_stage, 7);
        }
    } else if (SUCCEEDED(hr)) {
        hr = read_mix(client, h);
        if (FAILED(hr)) InterlockedExchange(&g_stage, 7);
        WAVEFORMATEX *mix = NULL;
        if (SUCCEEDED(hr)) {
            hr = client->lpVtbl->GetMixFormat(client, &mix);
            if (FAILED(hr)) InterlockedExchange(&g_stage, 8);
        }
        if (SUCCEEDED(hr)) {
            hr = client->lpVtbl->Initialize(client, AUDCLNT_SHAREMODE_SHARED, flags_stream, 0, 0, mix, NULL);
            if (FAILED(hr)) InterlockedExchange(&g_stage, 9);
            if (mix) CoTaskMemFree(mix);
        }
    }
    IAudioCaptureClient *cap = NULL;
    if (SUCCEEDED(hr)) { hr = client->lpVtbl->GetService(client, &kIID_IAudioCaptureClient, (void **)&cap); if (FAILED(hr)) InterlockedExchange(&g_stage, 10); }
    if (SUCCEEDED(hr)) {
        HRESULT event_hr = client->lpVtbl->SetEventHandle(client, h->stream_ev);
        hr = event_hr == AUDCLNT_E_EVENTHANDLE_NOT_EXPECTED ? S_OK : event_hr;
        if (SUCCEEDED(hr)) hr = client->lpVtbl->Start(client);
    }
    h->init_hr = hr;
    InterlockedExchange(&h->init_done, 1); SetEvent(h->init_ev);
    if (FAILED(hr)) {
        if (cap) cap->lpVtbl->Release(cap);
        if (client) client->lpVtbl->Release(client);
        CoUninitialize();
        return 1;
    }
    BYTE *conv = (BYTE *)malloc(1 << 20);
    while (WaitForSingleObject(h->stop_ev, 0) == WAIT_TIMEOUT) {
        DWORD w = WaitForSingleObject(h->stream_ev, 100);
        (void)w; /* timeout also drains: polling fallback when no event callback */
        for (;;) {
            UINT32 next_frames = 0;
            HRESULT ghr = cap->lpVtbl->GetNextPacketSize(cap, &next_frames);
            if (FAILED(ghr) || next_frames == 0) { ResetEvent(h->stream_ev); break; }
            BYTE *data = NULL; UINT32 frames = 0; DWORD fl = 0;
            UINT64 devpos = 0; UINT64 qpcpos = 0;
            HRESULT bhr = cap->lpVtbl->GetBuffer(cap, &data, &frames, &fl, &devpos, &qpcpos);
            if (bhr == S_OK && frames > 0 && conv && frames * h->channels <= (1 << 19)) {
                int nb = 0;
                if (fl & AUDCLNT_BUFFERFLAGS_SILENT) {
                    nb = frames * h->channels * 2;
                    memset(conv, 0, nb);
                } else if (data) nb = convert_to_s16(h, data, frames, conv, 1 << 20);
                if (nb > 0) {
                    Packet *p = (Packet *)calloc(1, sizeof(Packet));
                    p->pcm = (BYTE *)malloc(nb); memcpy(p->pcm, conv, nb);
                    p->frames = frames; p->pcm_bytes = (UINT32)nb;
                    p->devpos = devpos; // WASAPI timestamps use 100 ns units regardless of the QPC clock.
                    LARGE_INTEGER clock;
                    QueryPerformanceFrequency(&clock);
                    p->qpcpos = (LONGLONG)((qpcpos / 10000000) * clock.QuadPart +
                                           (qpcpos % 10000000) * clock.QuadPart / 10000000); p->flags = fl;
                    ring_push(h, p);
                }
            }
            if (bhr == S_OK) cap->lpVtbl->ReleaseBuffer(cap, frames);
            if (FAILED(bhr)) break;
        }
    }
    client->lpVtbl->Stop(client);
    free(conv);
    if (cap) cap->lpVtbl->Release(cap);
    if (client) client->lpVtbl->Release(client);
    CoUninitialize();
    return 0;
}

/* ---------- tone player (proof stimulus on default render) ---------- */
typedef struct ToneArgs { int freq; int millis; } ToneArgs;
static DWORD WINAPI tone_thread(LPVOID p) {
    ToneArgs *a = (ToneArgs *)p;
    int freq = a->freq, millis = a->millis; free(a);
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) return 1;
    IMMDeviceEnumerator *en = NULL;
    hr = CoCreateInstance(&kCLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &kIID_IMMDeviceEnumerator, (void **)&en);
    if (FAILED(hr)) { CoUninitialize(); return 1; }
    IMMDevice *dev = NULL;
    hr = en->lpVtbl->GetDefaultAudioEndpoint(en, eRender, eMultimedia, &dev);
    en->lpVtbl->Release(en);
    if (FAILED(hr)) { CoUninitialize(); return 1; }
    IAudioClient *client = NULL;
    hr = dev->lpVtbl->Activate(dev, &kIID_IAudioClient, CLSCTX_ALL, NULL, (void **)&client);
    dev->lpVtbl->Release(dev);
    if (FAILED(hr)) { CoUninitialize(); return 1; }
    WAVEFORMATEX *mix = NULL;
    hr = client->lpVtbl->GetMixFormat(client, &mix);
    if (SUCCEEDED(hr)) hr = client->lpVtbl->Initialize(client, AUDCLNT_SHAREMODE_SHARED, 0, 0, 0, mix, NULL);
    IAudioRenderClient *ren = NULL;
    if (SUCCEEDED(hr)) hr = client->lpVtbl->GetService(client, &kIID_IAudioRenderClient, (void **)&ren);
    if (FAILED(hr)) { if (mix) CoTaskMemFree(mix); client->lpVtbl->Release(client); CoUninitialize(); return 1; }
    UINT32 rate = mix->nSamplesPerSec, ch = mix->nChannels;
    int is_float = (mix->wFormatTag == 3) || (mix->wFormatTag == 0xFFFE &&
        ((WAVEFORMATEXTENSIBLE *)mix)->SubFormat.Data1 == 3);
    UINT32 bps = mix->wBitsPerSample ? mix->wBitsPerSample : 32;
    client->lpVtbl->Start(client);
    LARGE_INTEGER t0; QueryPerformanceCounter(&t0);
    double phase = 0.0;
    BYTE *buf = (BYTE *)malloc(1 << 16);
    for (;;) {
        LARGE_INTEGER now; QueryPerformanceCounter(&now);
        double elapsed_ms = (double)(now.QuadPart - t0.QuadPart) * 1000.0 / 10000000.0;
        if (elapsed_ms >= millis) break;
        UINT32 pad = 0;
        hr = client->lpVtbl->GetCurrentPadding(client, &pad);
        if (FAILED(hr)) break;
        UINT32 avail = 0;
        /* poll a fixed chunk; GetBuffer fails cleanly when buffer is full */
        UINT32 capacity = 0;
        /* IAudioClient has no plain GetBufferSize in v1; poll with fixed chunk */
        capacity = pad + 480;
        avail = capacity > pad ? capacity - pad : 0;
        if (avail == 0) { Sleep(5); continue; }
        BYTE *data = NULL;
        hr = ren->lpVtbl->GetBuffer(ren, avail, &data);
        if (FAILED(hr) || !data) { Sleep(5); continue; }
        UINT32 bpf = ch * (bps / 8);
        for (UINT32 i = 0; i < avail; i++) {
            double s = sin(phase) * 0.5;
            phase += 6.283185307179586 * freq / (double)rate;
            if (phase > 6.283185307179586) phase -= 6.283185307179586;
            for (UINT32 c = 0; c < ch; c++) {
                BYTE *dst = data + i * bpf + c * (bps / 8);
                if (is_float && bps == 32) { float f = (float)s; memcpy(dst, &f, 4); }
                else if (bps == 16) { short v = clamp16(s * 32767.0); memcpy(dst, &v, 2); }
                else if (bps == 32) { int v = (int)(s * 2147483647.0); memcpy(dst, &v, 4); }
                else if (bps == 24) { int v = (int)(s * 8388607.0); dst[0]=(BYTE)v; dst[1]=(BYTE)(v>>8); dst[2]=(BYTE)(v>>16); }
            }
        }
        ren->lpVtbl->ReleaseBuffer(ren, avail, 0);
        (void)buf;
    }
    free(buf);
    client->lpVtbl->Stop(client);
    if (mix) CoTaskMemFree(mix);
    if (ren) ren->lpVtbl->Release(ren);
    client->lpVtbl->Release(client);
    CoUninitialize();
    return 0;
}

/* ---------- process enumeration ---------- */
static int name_is_discord(const WCHAR *n) {
    return _wcsicmp(n, L"Discord.exe") == 0 || _wcsicmp(n, L"DiscordCanary.exe") == 0 || _wcsicmp(n, L"DiscordPTB.exe") == 0 ||
           !_wcsicmp(n, L"DiscordDevelopment.exe") || !_wcsicmp(n, L"DiscordAlpha.exe") ||
           !_wcsicmp(n, L"Vesktop.exe") || !_wcsicmp(n, L"ArmCord.exe") || !_wcsicmp(n, L"Legcord.exe");
}
static int scan_discord(DWORD *root_out) {
    DWORD matched[64]; DWORD parents[64]; int n = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return -1;
    PROCESSENTRY32W e; memset(&e, 0, sizeof(e)); e.dwSize = sizeof(e);
    if (Process32FirstW(snap, &e)) {
        do {
            if (name_is_discord(e.szExeFile) && n < 64) {
                matched[n] = e.th32ProcessID; parents[n] = e.th32ParentProcessID; n++;
            }
        } while (Process32NextW(snap, &e));
    }
    CloseHandle(snap);
    InterlockedExchange(&g_discord_matched, n);
    DWORD root = 0; int roots = 0;
    for (int i = 0; i < n; i++) {
        int parent_matched = 0;
        for (int j = 0; j < n; j++) if (matched[j] == parents[i]) parent_matched = 1;
        if (!parent_matched) { roots++; if (root == 0 || matched[i] < root) root = matched[i]; }
    }
    if (roots == 0 && n > 0) { root = matched[0]; roots = 1; for (int i = 1; i < n; i++) if (matched[i] < root) root = matched[i]; }
    InterlockedExchange(&g_discord_roots, roots);
    if (root_out) *root_out = root;
    return (int)root;
}
static const char *g_excluded[] = {"explorer.exe","dwm.exe","csrss.exe","winlogon.exe","fontdrvhost.exe","sihost.exe","shellexperiencehost.exe","startmenuexperiencehost.exe","textinputhost.exe","applicationframehost.exe"};
static int pid_is_excluded(DWORD pid) {
    if (pid == 0 || pid == 4) return 1;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W e; memset(&e, 0, sizeof(e)); e.dwSize = sizeof(e);
    int found = 0;
    if (Process32FirstW(snap, &e)) {
        do {
            if (e.th32ProcessID == pid) {
                found = 1;
                if (name_is_discord(e.szExeFile)) { CloseHandle(snap); return 1; }
                for (size_t i = 0; i < sizeof(g_excluded)/sizeof(g_excluded[0]); i++) {
                    WCHAR w[64]; MultiByteToWideChar(CP_ACP, 0, g_excluded[i], -1, w, 64);
                    if (_wcsicmp(e.szExeFile, w) == 0) { CloseHandle(snap); return 1; }
                }
                break;
            }
        } while (Process32NextW(snap, &e));
    }
    CloseHandle(snap);
    return found ? 0 : 1;
}

/* ---------- public Blood FFI API ---------- */
static AudioHandle *get_handle(int id) {
    if (id < 0 || id >= MAX_HANDLES) return NULL;
    return g_handles[id].used ? &g_handles[id] : NULL;
}
static int open_kind(int kind, DWORD pid) {
    for (int i = 0; i < MAX_HANDLES; i++) {
        if (g_handles[i].used) continue;
        AudioHandle *h = &g_handles[i];
        memset(h, 0, sizeof(*h));
        h->used = 1; h->kind = kind; h->pid = pid;
        InitializeCriticalSection(&h->lock);
        h->stop_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
        h->init_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
        h->wake_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
        h->stream_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
        h->thread = CreateThread(NULL, 0, capture_thread, h, 0, NULL);
        if (!h->thread) { set_hr(E_FAIL); h->used = 0; return -1; }
        DWORD w = WaitForSingleObject(h->init_ev, 6000);
        if (w != WAIT_OBJECT_0) {
            set_hr(WAIT_TIMEOUT);
        } else if (FAILED(h->init_hr)) {
            set_hr(h->init_hr);
        } else {
            return i;
        }
        SetEvent(h->stop_ev);
        WaitForSingleObject(h->thread, 3000);
        CloseHandle(h->thread); CloseHandle(h->stop_ev);
        CloseHandle(h->init_ev); CloseHandle(h->wake_ev); CloseHandle(h->stream_ev);
        DeleteCriticalSection(&h->lock);
        h->used = 0;
        return -1;
    }
    set_hr(E_FAIL);
    return -1;
}

int bloop_audio_open_mic(void) { return open_kind(KIND_MIC, 0); }
int bloop_audio_open_desktop(void) { return open_kind(KIND_DESKTOP, 0); }
int bloop_audio_open_process(unsigned int pid) { return open_kind(KIND_PROCESS, pid); }

// Stable logical handles keep mux stream numbers fixed while apps come and go.
typedef struct { int handle; ULONGLONG poll; } Route;
static Route routes[2] = {{-1,0}, {-1,0}};
static Route *route_for(int id) { return id == 100 || id == 101 ? &routes[id - 100] : NULL; }

static int game_identity(WCHAR *path, const WCHAR *cls) {
    CharLowerBuffW(path, (DWORD)wcslen(path));
    const WCHAR *name = wcsrchr(path, L'\\');
    name = name ? name + 1 : path;
    if (name_is_discord(name) || wcsstr(name, L"launcher") || wcsstr(name, L"crashreport") ||
        wcsstr(name, L"helper") || wcsstr(name, L"wallpaper") || wcsstr(name, L"obs64") ||
        wcsstr(name, L"chrome") || wcsstr(name, L"firefox") || wcsstr(name, L"msedge") ||
        wcsstr(name, L"webview") || wcsstr(name, L"editor") ||
        wcsstr(name, L"unins") || wcsstr(name, L"updater")) return 0;
    return !_wcsicmp(cls, L"UnityWndClass") || !_wcsicmp(cls, L"UnrealWindow") ||
           !_wcsicmp(cls, L"Valve001") || !_wcsicmp(cls, L"Godot") ||
           wcsstr(name, L"-win64-shipping.exe") || wcsstr(path, L"\\steamapps\\common\\") ||
           wcsstr(path, L"\\gog games\\") || wcsstr(path, L"\\xboxgames\\") ||
           (wcsstr(path, L"\\epic games\\") && !wcsstr(path, L"\\launcher\\")) ||
           !wcscmp(name, L"robloxplayerbeta.exe") || !wcscmp(name, L"minecraft.windows.exe") ||
           !wcscmp(name, L"league of legends.exe") || !wcscmp(name, L"overwatch.exe") ||
           !wcscmp(name, L"wow.exe") || !wcscmp(name, L"r5apex.exe") ||
           (!wcscmp(name, L"javaw.exe") && !_wcsicmp(cls,L"GLFW30"));
}

static BOOL CALLBACK find_game(HWND window, LPARAM target) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (!pid || pid == GetCurrentProcessId() || !IsWindowVisible(window) ||
        GetWindow(window, GW_OWNER) || (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) return TRUE;
    WCHAR path[2048], cls[128];
    DWORD length = ARRAYSIZE(path);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return TRUE;
    BOOL ok = QueryFullProcessImageNameW(process, 0, path, &length);
    CloseHandle(process);
    if (!ok || !GetClassNameW(window, cls, ARRAYSIZE(cls)) || !game_identity(path, cls)) return TRUE;
    *(DWORD *)target = pid;
    return FALSE;
}

int bloop_audio_close(int handle) {
    Route *route = route_for(handle);
    if (route) {
        handle = route->handle;
        route->handle = -1;
        route->poll = 0;
        if (handle < 0) return 0;
    }
    AudioHandle *h = get_handle(handle);
    if (!h) return -1;
    SetEvent(h->stop_ev);
    if (h->thread) { WaitForSingleObject(h->thread, 3000); CloseHandle(h->thread); }
    Packet *p;
    while ((p = ring_pop(h)) != NULL) { free(p->pcm); free(p); }
    CloseHandle(h->stop_ev); CloseHandle(h->init_ev); CloseHandle(h->wake_ev); CloseHandle(h->stream_ev);
    DeleteCriticalSection(&h->lock);
    h->used = 0;
    return 0;
}

static void put_u64(BYTE *d, unsigned long long v) { memcpy(d, &v, 8); }
static void put_u32(BYTE *d, unsigned int v) { memcpy(d, &v, 4); }

int bloop_audio_next(int handle, unsigned char *buf, size_t len) {
    Route *route = route_for(handle);
    if (route) {
        ULONGLONG now = GetTickCount64();
        if (now >= route->poll) {
            route->poll = now + 1200;
            DWORD wanted = 0;
            if (handle == 100) scan_discord(&wanted);
            else EnumWindows(find_game, (LPARAM)&wanted);
            AudioHandle *old = get_handle(route->handle);
            if (old && (old->pid != wanted || WaitForSingleObject(old->thread, 0) == WAIT_OBJECT_0)) {
                bloop_audio_close(route->handle);
                route->handle = -1;
            }
            if (wanted && route->handle < 0) route->handle = open_kind(KIND_TRACKED, wanted);
        }
        handle = route->handle;
        if (handle < 0) return 0;
    }
    AudioHandle *h = get_handle(handle);
    if (!h || !buf) return -1;
    Packet *p = ring_pop(h);
    if (!p) return 0;
    if (len < (size_t)p->pcm_bytes + TRAILER_BYTES) {
        /* put it back at head */
        EnterCriticalSection(&h->lock);
        h->head = (h->head + RING_CAP - 1) % RING_CAP; h->ring[h->head] = p; h->count++;
        LeaveCriticalSection(&h->lock);
        return -2;
    }
    memcpy(buf, p->pcm, p->pcm_bytes);
    BYTE *t = buf + p->pcm_bytes;
    put_u64(t + 0, p->frames);
    put_u64(t + 8, (unsigned long long)p->qpcpos);
    put_u64(t + 16, p->devpos);
    put_u64(t + 24, p->flags);
    put_u64(t + 32, (unsigned long long)h->dropped);
    int frames = (int)p->frames;
    free(p->pcm); free(p);
    return frames;
}

int bloop_audio_format(int handle, unsigned char *buf, size_t len) {
    if (route_for(handle) && buf && len >= 20) {
        put_u32(buf, 48000); put_u32(buf+4, 2); put_u32(buf+8, 16);
        put_u32(buf+12, 0); put_u32(buf+16, 16);
        return 0;
    }
    AudioHandle *h = get_handle(handle);
    if (!h || !buf || len < 20) return -1;
    put_u32(buf + 0, h->rate);
    put_u32(buf + 4, h->channels);
    put_u32(buf + 8, h->bits);
    put_u32(buf + 12, h->is_float ? 1 : 0);
    put_u32(buf + 16, h->valid_bits);
    return 0;
}

int bloop_audio_stage(void) { return (int)g_stage; }
int bloop_audio_dbg(unsigned char *buf, size_t len) {
    if (!buf || len < 24) return -1;
    for (int i = 0; i < 6; i++) put_u32(buf + i * 4, (unsigned int)g_dbg[i]);
    return 0;
}
int bloop_audio_last_error(int handle) {
    AudioHandle *h = get_handle(handle);
    if (h) return (int)h->init_hr;
    return (int)g_last_hr;
}
long long bloop_audio_qpc_now(void) {
    LARGE_INTEGER v; QueryPerformanceCounter(&v); return (long long)v.QuadPart;
}
long long bloop_audio_qpc_freq(void) {
    LARGE_INTEGER v; QueryPerformanceFrequency(&v); return (long long)v.QuadPart;
}
int bloop_audio_sleep_ms(int ms) { Sleep(ms > 0 ? ms : 0); return 0; }
int bloop_audio_own_pid(void) { return (int)GetCurrentProcessId(); }
int bloop_audio_discord_root(void) { DWORD r = 0; int v = scan_discord(&r); return v == 0 ? -1 : v; }
int bloop_audio_discord_matched(void) { return (int)g_discord_matched; }
int bloop_audio_discord_roots(void) { return (int)g_discord_roots; }
int bloop_audio_foreground_pid(void) {
    HWND w = GetForegroundWindow();
    if (!w) return -1;
    DWORD pid = 0; GetWindowThreadProcessId(w, &pid);
    return pid ? (int)pid : -1;
}
int bloop_audio_is_excluded_pid(int pid) { return pid_is_excluded((DWORD)pid); }
typedef struct RTL_OSVERSIONINFOW_X { ULONG dwSize; ULONG major; ULONG minor; ULONG build; ULONG platform; WCHAR csd[128]; } RTL_OSVERSIONINFOW_X;
int bloop_audio_os_build(void) {
    typedef LONG (WINAPI *RtlGetVersion_t)(RTL_OSVERSIONINFOW_X *);
    HMODULE n = GetModuleHandleW(L"ntdll.dll");
    if (!n) return 0;
    RtlGetVersion_t f = (RtlGetVersion_t)(void *)GetProcAddress(n, "RtlGetVersion");
    if (!f) return 0;
    RTL_OSVERSIONINFOW_X v; memset(&v, 0, sizeof(v)); v.dwSize = sizeof(v);
    if (f(&v) != 0) return 0;
    return (int)v.build;
}
int bloop_audio_play_tone(int freq_hz, int millis) {
    /* DISABLED per owner audio-safety protocol: never render to an output
       device. Capture-to-file analysis only. tone_thread is unreachable. */
    (void)freq_hz; (void)millis;
    return -2;
}
