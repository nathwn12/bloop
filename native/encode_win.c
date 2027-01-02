#include <windows.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/channel_layout.h>
#include <libavutil/dict.h>
#include <libavutil/error.h>
#include <libavutil/frame.h>
#include <libavutil/opt.h>
#include <libavutil/pixfmt.h>
#include <libavutil/hwcontext.h>
#include <dxgi.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>

static SwsContext *scaler;

static AVCodecContext *g_enc;
static AVPacket *g_pending;
static AVBufferRef *g_hw_device_ctx;
// Capture runs on one thread. A clip temporarily selects its own output.
typedef struct {
    AVFormatContext *ctx;
    int video_stream, header_done;
    int64_t last_dts[16], last_pts[16];
} MuxOutput;
static MuxOutput outputs[2];
static MuxOutput *output = &outputs[0];
#define g_fmt (output->ctx)
#define g_video_stream (output->video_stream)
#define g_header_done (output->header_done)

int32_t bloop_mux_select(int32_t clip) {
    output = &outputs[clip != 0];
    return 0;
}
static char g_err[320];

static void set_ff_err(int ret, const char *what) {
    char buf[128];
    buf[0] = 0;
    av_strerror(ret, buf, sizeof(buf));
    snprintf(g_err, sizeof(g_err), "%s failed: %d %s", what, ret, buf);
}

static void set_msg(const char *msg) {
    snprintf(g_err, sizeof(g_err), "%s", msg);
}

static int copy_bytes(const uint8_t *p, size_t n, char *out, size_t cap) {
    if (n >= cap) {
        set_msg("path/string too long");
        return -1;
    }
    if (n > 0 && p) memcpy(out, p, n);
    out[n] = 0;
    return 0;
}

static int copy_out(const char *s, uint8_t *buf, size_t cap) {
    size_t len = strlen(s);
    if (len > cap) len = cap;
    if (len > 0) memcpy(buf, s, len);
    return (int)len;
}

static int utf8_to_wide(const uint8_t *p, size_t n, wchar_t *out, int cap) {
    char tmp[1024];
    if (copy_bytes(p, n, tmp, sizeof(tmp)) < 0) return -1;
    int r = MultiByteToWideChar(CP_UTF8, 0, tmp, -1, out, cap);
    return r > 0 ? 0 : -1;
}

static void put_i32(uint8_t *b, size_t off, int32_t v) {
    uint32_t u = (uint32_t)v;
    b[off] = (uint8_t)(u & 0xFF);
    b[off + 1] = (uint8_t)((u >> 8) & 0xFF);
    b[off + 2] = (uint8_t)((u >> 16) & 0xFF);
    b[off + 3] = (uint8_t)((u >> 24) & 0xFF);
}

static void put_i64(uint8_t *b, size_t off, int64_t v) {
    uint64_t u = (uint64_t)v;
    for (int i = 0; i < 8; i++) b[off + (size_t)i] = (uint8_t)((u >> (8 * i)) & 0xFF);
}

static const char *backend_name(int32_t id) {
    switch (id) {
        case 0: return "av1_amf";
        case 1: return "hevc_amf";
        case 2: return "h264_amf";
        case 3: return "av1_nvenc";
        case 4: return "hevc_nvenc";
        case 5: return "h264_nvenc";
        case 6: return "av1_qsv";
        case 7: return "hevc_qsv";
        case 8: return "h264_qsv";
        default: return "av1_amf";
    }
}

int32_t bloop_ff_init(const uint8_t *dir, size_t dir_len) {
    g_err[0] = 0;
    if (dir_len > 0) {
        wchar_t wdir[1024];
        if (utf8_to_wide(dir, dir_len, wdir, 1024) < 0) {
            set_msg("runtime dir utf8 conversion failed");
            return -901;
        }
        SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_USER_DIRS);
        if (!AddDllDirectory(wdir)) {
            snprintf(g_err, sizeof(g_err), "AddDllDirectory(%ws) failed gle=%lu", wdir, GetLastError());
            return -902;
        }
    }
    av_log_set_level(AV_LOG_WARNING);
    return 0;
}

int32_t bloop_ff_last_error(uint8_t *buf, size_t cap) {
    return copy_out(g_err, buf, cap);
}

int32_t bloop_ff_exe_dir(uint8_t *buf, size_t cap) {
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return -1;
    for (DWORD i = n; i > 0; i--) {
        if (path[i - 1] == L'\\' || path[i - 1] == L'/') {
            path[i - 1] = 0;
            break;
        }
    }
    int len = WideCharToMultiByte(CP_UTF8, 0, path, -1, NULL, 0, NULL, NULL);
    if (len <= 0 || (size_t)len > cap) return -1;
    char tmp[1024];
    if (WideCharToMultiByte(CP_UTF8, 0, path, -1, tmp, sizeof(tmp), NULL, NULL) <= 0) return -1;
    for (char *c = tmp; *c; c++) if (*c == '\\') *c = '/';
    return copy_out(tmp, buf, cap);
}

int32_t bloop_ff_encoder_exists(int32_t backend) {
    return avcodec_find_encoder_by_name(backend_name(backend)) ? 1 : 0;
}

static int supports_hybrid(AVFormatContext *fmt) {
    void *priv = fmt->priv_data;
    const AVOption *flags = priv ? av_opt_find(priv, "movflags", NULL, 0, 0) : NULL;
    int value = 0;
    return flags && av_opt_eval_flags(priv, flags, "hybrid_fragmented", &value) >= 0 && value;
}

int32_t bloop_ff_hybrid_supported(void) {
    g_err[0] = 0;
    AVFormatContext *fmt = NULL;
    if (avformat_alloc_output_context2(&fmt, NULL, "mp4", NULL) < 0 || !fmt) return 0;
    int found = supports_hybrid(fmt);
    avformat_free_context(fmt);
    return found;
}

static void release_video_encoder(void) {
    if (g_pending) { av_packet_free(&g_pending); g_pending = NULL; }
    if (g_enc) { avcodec_free_context(&g_enc); g_enc = NULL; }
    if (g_hw_device_ctx) { av_buffer_unref(&g_hw_device_ctx); g_hw_device_ctx = NULL; }
}

// Best-effort CUDA device count via the NVIDIA driver DLL (no link-time CUDA dependency).
static int bloop_cuda_device_count(void) {
    HMODULE lib = LoadLibraryA("nvcuda.dll");
    if (!lib) return 0;
    int (*cu_init)(unsigned int) = (int (*)(unsigned int))GetProcAddress(lib, "cuInit");
    int (*cu_count)(int *) = (int (*)(int *))GetProcAddress(lib, "cuDeviceGetCount");
    int count = 0;
    if (cu_init && cu_count && cu_init(0) == 0 && cu_count(&count) == 0 && count > 0) {
        if (count > 8) count = 8;
    } else count = 0;
    FreeLibrary(lib);
    return count;
}

// FFmpeg hwdevice_ctx for the requested DXGI adapter and encoder family.
// AMF has no AVOption for the GPU: D3D11VA(dxgi_index) -> derived AMF context.
// QSV has no "gpu" option: child_device_type=d3d11va, child_device=dxgi_index.
// NVENC maps CUDA ordinals via the "gpu" AVOption in bloop_enc_open.
static int create_bound_hw_device(int32_t backend, int32_t dxgi_index, AVBufferRef **out) {
    *out = NULL;
    if (dxgi_index < 0) return 0;
    char dev[32];
    snprintf(dev, sizeof(dev), "%d", dxgi_index);
    int ret;
    if (backend <= 2) {
        AVBufferRef *d3d = NULL;
        ret = av_hwdevice_ctx_create(&d3d, AV_HWDEVICE_TYPE_D3D11VA, dev, NULL, 0);
        if (ret < 0) { set_ff_err(ret, "d3d11va hwdevice"); return ret; }
        ret = av_hwdevice_ctx_create_derived(out, AV_HWDEVICE_TYPE_AMF, d3d, 0);
        av_buffer_unref(&d3d);
        if (ret < 0) { set_ff_err(ret, "amf hwdevice derive"); return ret; }
        return 0;
    }
    if (backend >= 6) {
        AVDictionary *opts = NULL;
        av_dict_set(&opts, "child_device_type", "d3d11va", 0);
        av_dict_set(&opts, "child_device", dev, 0);
        ret = av_hwdevice_ctx_create(out, AV_HWDEVICE_TYPE_QSV, NULL, opts, 0);
        av_dict_free(&opts);
        if (ret < 0) { set_ff_err(ret, "qsv hwdevice"); return ret; }
        return 0;
    }
    return 0;
}

int32_t bloop_enc_open(int32_t backend, int32_t w, int32_t h, int32_t fps, int32_t gop, int32_t bitrate, int32_t preset, int32_t max_b, int32_t tune_vbr, int32_t dxgi_index) {
    g_err[0] = 0;
    release_video_encoder();
    const char *name = backend_name(backend);
    const AVCodec *codec = avcodec_find_encoder_by_name(name);
    if (!codec) {
        snprintf(g_err, sizeof(g_err), "encoder %s not found in this FFmpeg build", name);
        return -100;
    }
    // Explicit binding first; always allow one clean driver-default retry so an
    // unusable explicit device does not regress a working single-GPU setup.
    int attempts = 1;
    if (dxgi_index >= 0) {
        if (backend >= 3 && backend <= 5) {
            int cuda = bloop_cuda_device_count();
            attempts = (cuda > 0 ? cuda : 1) + 1;
        } else {
            attempts = 2;
        }
    }
    int last_ret = -1;
    for (int attempt = 0; attempt < attempts; attempt++) {
        int explicit = attempt < attempts - 1;
        AVBufferRef *hw = NULL;
        if (explicit && dxgi_index >= 0 && (backend <= 2 || backend >= 6)) {
            int hret = create_bound_hw_device(backend, dxgi_index, &hw);
            if (hret < 0) { last_ret = hret; continue; }
        }
        g_enc = avcodec_alloc_context3(codec);
        if (!g_enc) {
            av_buffer_unref(&hw);
            set_msg("avcodec_alloc_context3 failed");
            return -101;
        }
        g_enc->width = w & ~1;
        g_enc->height = h & ~1;
        g_enc->pix_fmt = AV_PIX_FMT_NV12;
        g_enc->time_base = (AVRational){1, fps > 0 ? fps : 30};
        g_enc->framerate = (AVRational){fps > 0 ? fps : 30, 1};
        g_enc->gop_size = gop > 0 ? gop : 60;
        g_enc->max_b_frames = max_b;
        g_enc->flags |= AV_CODEC_FLAG_CLOSED_GOP;
        g_enc->bit_rate = bitrate;
        g_enc->colorspace = AVCOL_SPC_SMPTE170M;
        g_enc->color_range = AVCOL_RANGE_MPEG;
        AVDictionary *dict = NULL;
        if (backend <= 2) {
            const char *preset_name = preset == 0 ? "speed" : preset == 2 ? "quality" : "balanced";
            av_dict_set(&dict, "usage", backend == 0 ? "lowlatency_high_quality" : "high_quality", 0);
            if (backend == 0) {
                if (tune_vbr) {
                    // One second of peak-constrained VBR buffering for motion bursts.
                    g_enc->rc_max_rate = (int64_t)bitrate * 3 / 2;
                    g_enc->rc_buffer_size = bitrate;
                }
                av_dict_set(&dict, "async_depth", "2", 0);
                av_dict_set(&dict, "preanalysis", "false", 0);
            }
            av_dict_set(&dict, "quality", preset_name, 0);
            av_dict_set(&dict, "preset", preset_name, 0);
            av_dict_set(&dict, "rc", "vbr_peak", 0);
            av_dict_set(&dict, "pa_scene_change_detection_enable", "false", 0);
            av_dict_set(&dict, "forced_idr", "true", 0);
        } else if (backend <= 5) {
            const char *preset_name = preset == 0 ? "p1" : preset == 2 ? "p7" : "p4";
            av_dict_set(&dict, "preset", preset_name, 0);
            av_dict_set(&dict, "rc", "vbr", 0);
            av_dict_set(&dict, "aq-mode", "1", 0);
            if (explicit && dxgi_index >= 0) {
                char gpu[16];
                snprintf(gpu, sizeof(gpu), "%d", attempt);
                av_dict_set(&dict, "gpu", gpu, 0);
            }
        } else {
            const char *preset_name = preset == 0 ? "veryfast" : preset == 2 ? "veryslow" : "medium";
            av_dict_set(&dict, "preset", preset_name, 0);
        }
        if (hw) { g_enc->hw_device_ctx = hw; hw = NULL; }
        int ret = avcodec_open2(g_enc, codec, &dict);
        av_dict_free(&dict);
        if (ret >= 0) {
            g_hw_device_ctx = g_enc->hw_device_ctx ? av_buffer_ref(g_enc->hw_device_ctx) : NULL;
            return 0;
        }
        last_ret = ret;
        av_buffer_unref(&hw);
        avcodec_free_context(&g_enc);
    }
    set_ff_err(last_ret, "avcodec_open2");
    return last_ret;
}

int32_t bloop_enc_extradata_len(void) {
    return (g_enc && g_enc->extradata) ? g_enc->extradata_size : 0;
}

int32_t bloop_enc_extradata(uint8_t *buf, size_t cap) {
    if (!g_enc || !g_enc->extradata) return -1;
    if (cap < (size_t)g_enc->extradata_size) return -2;
    memcpy(buf, g_enc->extradata, (size_t)g_enc->extradata_size);
    return g_enc->extradata_size;
}

int32_t bloop_enc_send_nv12(int32_t w, int32_t h, int64_t pts, int32_t force_idr, const uint8_t *y, size_t y_len, const uint8_t *uv, size_t uv_len) {
    g_err[0] = 0;
    if (!g_enc) { set_msg("encoder not open"); return -102; }
    w &= ~1;
    h &= ~1;
    if (y_len < (size_t)w * (size_t)h || uv_len < (size_t)w * (size_t)(h / 2)) {
        set_msg("nv12 buffer too small");
        return -103;
    }
    AVFrame *f = av_frame_alloc();
    if (!f) { set_msg("av_frame_alloc failed"); return -104; }
    f->format = AV_PIX_FMT_NV12;
    f->width = w;
    f->height = h;
    f->pts = pts;
    if (force_idr) f->pict_type = AV_PICTURE_TYPE_I;
    int ret = av_frame_get_buffer(f, 32);
    if (ret < 0) {
        set_ff_err(ret, "av_frame_get_buffer");
        av_frame_free(&f);
        return ret;
    }
    for (int32_t row = 0; row < h; row++)
        memcpy(f->data[0] + (size_t)row * (size_t)f->linesize[0], y + (size_t)row * (size_t)w, (size_t)w);
    for (int32_t row = 0; row < h / 2; row++)
        memcpy(f->data[1] + (size_t)row * (size_t)f->linesize[1], uv + (size_t)row * (size_t)w, (size_t)w);
    ret = avcodec_send_frame(g_enc, f);
    av_frame_free(&f);
    if (ret < 0) set_ff_err(ret, "avcodec_send_frame");
    return ret;
}

static void write_recv_meta(uint8_t *meta, size_t cap, AVPacket *pkt) {
    if (cap < 32) return;
    int64_t pts = pkt->pts != AV_NOPTS_VALUE ? pkt->pts : (pkt->dts != AV_NOPTS_VALUE ? pkt->dts : 0);
    int64_t dts = pkt->dts != AV_NOPTS_VALUE ? pkt->dts : pts;
    int64_t dur = pkt->duration > 0 ? pkt->duration : 1;
    put_i64(meta, 0, pts);
    put_i64(meta, 8, dts);
    put_i64(meta, 16, dur);
    put_i32(meta, 24, (pkt->flags & AV_PKT_FLAG_KEY) ? 1 : 0);
    put_i32(meta, 28, pkt->size);
}

int32_t bloop_enc_recv(uint8_t *meta, size_t meta_cap, uint8_t *data, size_t data_cap) {
    if (!g_enc) { set_msg("encoder not open"); return -105; }
    if (g_pending) {
        write_recv_meta(meta, meta_cap, g_pending);
        if (data_cap < (size_t)g_pending->size) return -2000;
        memcpy(data, g_pending->data, (size_t)g_pending->size);
        int size = g_pending->size;
        av_packet_free(&g_pending);
        return size;
    }
    AVPacket *pkt = av_packet_alloc();
    if (!pkt) { set_msg("av_packet_alloc failed"); return -106; }
    int ret = avcodec_receive_packet(g_enc, pkt);
    if (ret == AVERROR(EAGAIN)) {
        av_packet_free(&pkt);
        return 0;
    }
    if (ret == AVERROR_EOF) {
        av_packet_free(&pkt);
        return -1;
    }
    if (ret < 0) {
        set_ff_err(ret, "avcodec_receive_packet");
        av_packet_free(&pkt);
        return ret;
    }
    write_recv_meta(meta, meta_cap, pkt);
    if (data_cap < (size_t)pkt->size) {
        g_pending = pkt;
        set_msg("packet larger than caller buffer; retry with larger buffer");
        return -2000;
    }
    memcpy(data, pkt->data, (size_t)pkt->size);
    int size = pkt->size;
    av_packet_free(&pkt);
    return size;
}

int32_t bloop_enc_flush(void) {
    if (!g_enc) return -107;
    int ret = avcodec_send_frame(g_enc, NULL);
    if (ret < 0) set_ff_err(ret, "avcodec_send_frame(NULL)");
    return ret;
}

int32_t bloop_enc_close(void) {
    sws_freeContext(scaler);
    scaler = NULL;
    release_video_encoder();
    return 0;
}

static void mux_release_alloc(void) {
    if (!g_fmt) return;
    if (g_fmt->pb) { avio_close(g_fmt->pb); g_fmt->pb = NULL; }
    avformat_free_context(g_fmt);
    g_fmt = NULL;
    g_header_done = 0;
    g_video_stream = -1;
}

int32_t bloop_mux_alloc(int32_t backend, int32_t w, int32_t h, const uint8_t *path, size_t path_len, const uint8_t *extra, size_t extra_len) {
    g_err[0] = 0;
    if (g_fmt) { set_msg("mux already open"); return -121; }
    memset(output->last_dts, 0xFF, sizeof(output->last_dts));
    memset(output->last_pts, 0xFF, sizeof(output->last_pts));
    const char *name = backend_name(backend);
    const AVCodec *codec = avcodec_find_encoder_by_name(name);
    if (!codec) {
        snprintf(g_err, sizeof(g_err), "encoder %s not found for mux parameters", name);
        return -100;
    }
    char pathbuf[1024];
    if (copy_bytes(path, path_len, pathbuf, sizeof(pathbuf)) < 0) return -108;
    const AVOutputFormat *guessed = av_guess_format("mp4", NULL, NULL);
    int ret = avformat_alloc_output_context2(&g_fmt, guessed, NULL, pathbuf);
    if (ret < 0 || !g_fmt) {
        set_ff_err(ret < 0 ? ret : -109, "avformat_alloc_output_context2");
        return ret < 0 ? ret : -109;
    }
    ret = avio_open(&g_fmt->pb, pathbuf, AVIO_FLAG_WRITE);
    if (ret < 0) {
        set_ff_err(ret, "avio_open");
        avformat_free_context(g_fmt);
        g_fmt = NULL;
        return ret;
    }
    AVStream *st = avformat_new_stream(g_fmt, codec);
    if (!st) { set_msg("avformat_new_stream (video) failed"); mux_release_alloc(); return -110; }
    st->time_base = (AVRational){1, 1000};
    AVCodecContext *pctx = avcodec_alloc_context3(codec);
    if (!pctx) { set_msg("avcodec_alloc_context3 (mux params) failed"); mux_release_alloc(); return -111; }
    pctx->width = w & ~1;
    pctx->height = h & ~1;
    pctx->pix_fmt = AV_PIX_FMT_YUV420P;
    pctx->time_base = (AVRational){1, 1000};
    pctx->colorspace = AVCOL_SPC_SMPTE170M;
    pctx->color_range = AVCOL_RANGE_MPEG;
    if (extra_len > 0 && extra) {
        pctx->extradata = av_mallocz(extra_len + AV_INPUT_BUFFER_PADDING_SIZE);
        if (!pctx->extradata) { avcodec_free_context(&pctx); set_msg("av_mallocz extradata failed"); mux_release_alloc(); return -111; }
        memcpy(pctx->extradata, extra, extra_len);
        pctx->extradata_size = (int)extra_len;
    }
    int pret = avcodec_parameters_from_context(st->codecpar, pctx);
    avcodec_free_context(&pctx);
    if (pret < 0) {
        set_ff_err(pret, "avcodec_parameters_from_context");
        mux_release_alloc();
        return pret;
    }
    st->time_base = (AVRational){1, 1000};
    g_video_stream = st->index;
    g_header_done = 0;
    return 0;
}

static AVCodecContext *audio_context(int slot);

int32_t bloop_mux_add_audio(int32_t slot, int32_t sample_rate, int32_t channels, int32_t bitrate, const uint8_t *title, size_t title_len) {
    if (!g_fmt || g_header_done) return -112;
    AVCodecContext *enc = audio_context(slot);
    if (!enc || enc->sample_rate != sample_rate || enc->ch_layout.nb_channels != channels) return -113;
    AVStream *st = avformat_new_stream(g_fmt, NULL);
    if (!st) return AVERROR(ENOMEM);
    // Carry the actual encoder's parameters and extradata so MP4 headers always match.
    (void)bitrate;
    int rc = avcodec_parameters_from_context(st->codecpar, enc);
    if (rc < 0) return rc;
    st->time_base = enc->time_base;
    st->disposition = st->index == 1 ? AV_DISPOSITION_DEFAULT : 0;
    if (title_len > 0 && title) {
        char tbuf[256];
        if (copy_bytes(title, title_len, tbuf, sizeof(tbuf)) == 0 && tbuf[0])
            { av_dict_set(&st->metadata, "title", tbuf, 0); av_dict_set(&st->metadata, "handler_name", tbuf, 0); }
    }
    return st->index;
}

int32_t bloop_mux_write_header(uint8_t *meta, size_t meta_cap) {
    g_err[0] = 0;
    if (!g_fmt) { set_msg("mux not allocated"); return -114; }
    AVDictionary *dict = NULL;
    // Decide before writing any bytes. Never retry I/O or codec errors as a format change.
    const char *flags = supports_hybrid(g_fmt) ? "hybrid_fragmented" :
        "frag_keyframe+empty_moov+default_base_moof+delay_moov";
    int ret = av_dict_set(&dict, "movflags", flags, 0);
    if (ret >= 0) ret = avformat_write_header(g_fmt, &dict);
    av_dict_free(&dict);
    if (ret < 0) {
        set_ff_err(ret, "avformat_write_header");
        return ret;
    }
    g_header_done = 1;
    if (meta_cap >= 16) {
        AVRational tb = g_fmt->streams[g_video_stream]->time_base;
        put_i32(meta, 0, tb.num);
        put_i32(meta, 4, tb.den);
        put_i32(meta, 8, (int32_t)g_fmt->nb_streams);
        put_i32(meta, 12, g_video_stream);
    }
    return 0;
}

int32_t bloop_mux_write(int32_t stream_idx, int32_t key, int32_t src_num, int32_t src_den, int64_t pts, int64_t dts, int64_t dur, const uint8_t *data, size_t len) {
    if (!g_fmt || !g_header_done) { set_msg("mux header not written"); return -115; }
    if (stream_idx < 0 || (unsigned)stream_idx >= g_fmt->nb_streams ||
        (unsigned)stream_idx >= 16 || src_num <= 0 || src_den <= 0 || !data || len == 0 ||
        len > (size_t)INT32_MAX) {
        snprintf(g_err, sizeof(g_err), "invalid mux packet stream=%d src=%d/%d pts=%lld dts=%lld len=%zu",
                 stream_idx, src_num, src_den, (long long)pts, (long long)dts, len);
        return AVERROR(EINVAL);
    }
    if (pts == AV_NOPTS_VALUE || dts == AV_NOPTS_VALUE || pts < 0 || dts < 0) {
        snprintf(g_err, sizeof(g_err), "skipped negative/unknown timestamp stream=%d pts=%lld dts=%lld",
                 stream_idx, (long long)pts, (long long)dts);
        return 0;
    }
    AVPacket *pkt = av_packet_alloc();
    if (!pkt) { set_msg("av_packet_alloc failed"); return -106; }
    int ret = av_new_packet(pkt, (int)len);
    if (ret < 0) {
        set_ff_err(ret, "av_new_packet");
        av_packet_free(&pkt);
        return ret;
    }
    memcpy(pkt->data, data, len);
    pkt->pts = pts;
    pkt->dts = dts;
    pkt->duration = dur > 0 ? dur : 0;
    pkt->stream_index = stream_idx;
    if (key || stream_idx != g_video_stream) pkt->flags |= AV_PKT_FLAG_KEY;
    AVRational dst_tb = g_fmt->streams[stream_idx]->time_base;
    av_packet_rescale_ts(pkt, (AVRational){src_num, src_den}, dst_tb);
    // All timestamp validation and monotonicity history live in the destination
    // timebase (usually 1/1000 for MP4), never in the source fps/48k ticks.
    if (pkt->pts == AV_NOPTS_VALUE || pkt->dts == AV_NOPTS_VALUE || pkt->pts < 0 || pkt->dts < 0) {
        snprintf(g_err, sizeof(g_err), "skipped invalid rescaled timestamp stream=%d pts=%lld dts=%lld dst=%d/%d",
                 stream_idx, (long long)pkt->pts, (long long)pkt->dts, dst_tb.num, dst_tb.den);
        av_packet_free(&pkt);
        return 0;
    }
    if (pkt->dts > pkt->pts) pkt->dts = pkt->pts;
    if (pkt->dts <= output->last_dts[stream_idx]) {
        snprintf(g_err, sizeof(g_err), "skipped non-monotonic dts stream=%d dts=%lld last=%lld",
                 stream_idx, (long long)pkt->dts, (long long)output->last_dts[stream_idx]);
        av_packet_free(&pkt);
        return 0;
    }
    if (pkt->pts < output->last_pts[stream_idx]) {
        pkt->pts = output->last_pts[stream_idx];
        if (pkt->dts > pkt->pts) pkt->dts = pkt->pts;
    }
    pkt->pos = -1;
    ret = av_interleaved_write_frame(g_fmt, pkt);
    if (ret >= 0) {
        output->last_dts[stream_idx] = pkt->dts;
        output->last_pts[stream_idx] = pkt->pts;
    } else {
        char msg[256];
        snprintf(msg, sizeof(msg), "av_interleaved_write_frame stream=%d pts=%lld dts=%lld size=%d src=%d/%d dst=%d/%d",
                 stream_idx, (long long)pkt->pts, (long long)pkt->dts, pkt->size,
                 src_num, src_den, dst_tb.num, dst_tb.den);
        set_ff_err(ret, msg);
    }
    av_packet_free(&pkt);
    return ret;
}

int32_t bloop_mux_close(void) {
    if (!g_fmt) return -116;
    int ret = 0;
    if (g_header_done) ret = av_write_trailer(g_fmt);
    if (g_fmt->pb) {
        int close_rc = avio_close(g_fmt->pb);
        if (ret >= 0) ret = close_rc;
        g_fmt->pb = NULL;
    }
    avformat_free_context(g_fmt);
    g_fmt = NULL;
    g_header_done = 0;
    g_video_stream = -1;
    if (ret < 0) set_ff_err(ret, "av_write_trailer");
    return ret;
}

int32_t bloop_ff_rename(const uint8_t *from, size_t from_len, const uint8_t *to, size_t to_len) {
    wchar_t wf[1024];
    wchar_t wt[1024];
    if (utf8_to_wide(from, from_len, wf, 1024) < 0 || utf8_to_wide(to, to_len, wt, 1024) < 0) return -117;
    if (GetFileAttributesW(wt) != INVALID_FILE_ATTRIBUTES) {
        set_msg("publish target already exists (never overwrite)");
        return -120;
    }
    if (!MoveFileExW(wf, wt, MOVEFILE_COPY_ALLOWED)) {
        snprintf(g_err, sizeof(g_err), "rename failed gle=%lu", GetLastError());
        return -118;
    }
    return 0;
}

int32_t bloop_ff_delete(const uint8_t *path, size_t len) {
    wchar_t wpath[1024];
    if (utf8_to_wide(path, len, wpath, 1024) < 0) return -117;
    if (!DeleteFileW(wpath)) {
        DWORD gle = GetLastError();
        if (gle == ERROR_FILE_NOT_FOUND || gle == ERROR_PATH_NOT_FOUND) return 0;
        snprintf(g_err, sizeof(g_err), "delete failed gle=%lu", gle);
        return -119;
    }
    return 0;
}

static int clip8(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

int32_t bloop_bgra_to_nv12(uint8_t *nv12, size_t nv12_len, const uint8_t *src, size_t src_len, int32_t w, int32_t h) {
    g_err[0] = 0;
    w &= ~1;
    h &= ~1;
    if (w <= 0 || h <= 0) { set_msg("bgra_to_nv12 bad dims"); return -201; }
    if (nv12_len < (size_t)w * (size_t)h * 3 / 2 || src_len < (size_t)w * (size_t)h * 4) {
        set_msg("bgra_to_nv12 buffer too small");
        return -202;
    }
    uint8_t *y = nv12;
    uint8_t *uv = nv12 + (size_t)w * (size_t)h;
    for (int32_t row = 0; row < h; row++) {
        const uint8_t *sp = src + (size_t)row * (size_t)w * 4;
        uint8_t *dp = y + (size_t)row * (size_t)w;
        for (int32_t x = 0; x < w; x++) {
            const uint8_t *p = sp + (size_t)x * 4;
            int b = p[0], g = p[1], r = p[2];
            dp[x] = (uint8_t)clip8(16 + ((66 * r + 129 * g + 25 * b + 128) >> 8));
        }
    }
    for (int32_t row = 0; row < h; row += 2) {
        uint8_t *up = uv + (size_t)(row / 2) * (size_t)w;
        for (int32_t x = 0; x < w; x += 2) {
            int rs = 0, gs = 0, bs = 0;
            for (int dy = 0; dy < 2; dy++) {
                const uint8_t *sp = src + (size_t)(row + dy) * (size_t)w * 4 + (size_t)x * 4;
                rs += sp[2] + sp[6];
                gs += sp[1] + sp[5];
                bs += sp[0] + sp[4];
            }
            int r = rs >> 2, g = gs >> 2, b = bs >> 2;
            up[x] = (uint8_t)clip8(128 + ((-38 * r - 74 * g + 112 * b + 128) >> 8));
            up[x + 1] = (uint8_t)clip8(128 + ((112 * r - 94 * g - 18 * b + 128) >> 8));
        }
    }
    return 0;
}

int32_t bloop_scale_video(uint8_t *out, size_t len, const uint8_t *src, size_t size,
                          int w, int h, int vw, int vh) {
    if (vw == w && vh == h) return bloop_bgra_to_nv12(out, len, src, size, w, h);
    if (vw <= 0 || vh <= 0 || vw > w || vh > h || (vw | vh) & 1 ||
        len < (size_t)vw * vh * 3 / 2 || size < (size_t)w * h * 4) return -202;
    scaler = sws_getCachedContext(scaler, w, h, AV_PIX_FMT_BGRA, vw, vh, AV_PIX_FMT_NV12,
                                  SWS_BILINEAR, NULL, NULL, NULL);
    if (!scaler) return -203;
    const uint8_t *input[4] = {src};
    uint8_t *output_planes[4] = {out, out + (size_t)vw * vh};
    int strides[4] = {w * 4}, out_strides[4] = {vw, vw};
    return sws_scale(scaler, input, strides, 0, h, output_planes, out_strides) == vh ? 0 : -204;
}

typedef struct AacSlot {
    AVCodecContext *enc;
    SwrContext *swr;
    AVPacket *pending;
    AVPacket *pkt;
    float *acc0;
    float *acc1;
    int acc_frames;
    int acc_cap;
    int64_t next_pts;
    int64_t pending_pts;
    int64_t first_pts;
    int started;
    int first_set;
    int primed;
} AacSlot;

static AacSlot g_aac[4];
static AVCodecContext *audio_context(int slot) {
    return slot >= 0 && slot < 4 ? g_aac[slot].enc : NULL;
}

// Hold a single format for the lifetime of the replay ring, including record stops.
static const AVCodec *audio_codec;

static AVCodecContext *open_audio_codec(const AVCodec *codec, int bitrate) {
    if (!codec) return NULL;
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    if (!ctx) return NULL;
    ctx->sample_rate = 48000;
    av_channel_layout_default(&ctx->ch_layout, 2);
    // aac_send_frame writes either interleaved FLT or planar FLTP float.
    const enum AVSampleFormat *fmts = NULL;
    avcodec_get_supported_config(ctx, codec, AV_CODEC_CONFIG_SAMPLE_FORMAT, 0, (const void **)&fmts, NULL);
    enum AVSampleFormat fmt = fmts ? AV_SAMPLE_FMT_NONE : AV_SAMPLE_FMT_FLTP;
    if (fmts) {
        for (int i = 0; fmts[i] != AV_SAMPLE_FMT_NONE; i++) {
            if (fmts[i] == AV_SAMPLE_FMT_FLTP) { fmt = AV_SAMPLE_FMT_FLTP; break; }
            if (fmts[i] == AV_SAMPLE_FMT_FLT) fmt = AV_SAMPLE_FMT_FLT;
        }
    }
    if (codec->id == AV_CODEC_ID_OPUS) fmt = AV_SAMPLE_FMT_FLT;
    if (fmt == AV_SAMPLE_FMT_NONE) { avcodec_free_context(&ctx); return NULL; }
    ctx->sample_fmt = fmt;
    ctx->time_base = (AVRational){1,48000};
    ctx->bit_rate = bitrate;
    ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    if (codec->id == AV_CODEC_ID_OPUS) {
        ctx->compression_level = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS) >= 8 ? 10 : 6;
        av_opt_set(ctx->priv_data, "vbr", "on", 0);
        av_opt_set(ctx->priv_data, "frame_duration", "20", 0);
    }
    int need_extradata = codec->id == AV_CODEC_ID_OPUS || codec->id == AV_CODEC_ID_AAC;
    if (avcodec_open2(ctx, codec, NULL) < 0 ||
        (need_extradata && ctx->extradata_size <= 0) ||
        ctx->frame_size > 1152) {
        avcodec_free_context(&ctx);
        return NULL;
    }
    if (ctx->frame_size <= 0) ctx->frame_size = 960;
    return ctx;
}

// Ordered preference; every candidate must be writable by the MP4 muxer.
static AVCodecContext *open_preferred_audio_codec(int bitrate) {
    const AVOutputFormat *mp4 = av_guess_format("mp4", NULL, NULL);
    const struct { const char *name; enum AVCodecID id; } prefs[] = {
        {"libopus", AV_CODEC_ID_OPUS},
        {NULL,      AV_CODEC_ID_AAC},
        {NULL,      AV_CODEC_ID_MP3},
        {NULL,      AV_CODEC_ID_PCM_F32LE},
    };
    for (int i = 0; i < (int)(sizeof(prefs) / sizeof(prefs[0])); i++) {
        if (mp4 && avformat_query_codec(mp4, prefs[i].id, FF_COMPLIANCE_NORMAL) <= 0) continue;
        const AVCodec *c = prefs[i].name ? avcodec_find_encoder_by_name(prefs[i].name)
                                         : avcodec_find_encoder(prefs[i].id);
        AVCodecContext *ctx = open_audio_codec(c, bitrate);
        if (ctx) return ctx;
    }
    return NULL;
}

// Sources arrive in independent WASAPI bursts. Mix on the common 48 kHz
// timeline after a short holdback, without waiting on idle applications.
#define MIX_CAP 65536
static float mix_pcm[MIX_CAP][2];
static int64_t mix_cursor;


static void aac_free_slot(AacSlot *s) {
    if (s->pending) { av_packet_free(&s->pending); s->pending = NULL; }
    if (s->pkt) { av_packet_free(&s->pkt); s->pkt = NULL; }
    if (s->enc) { avcodec_free_context(&s->enc); s->enc = NULL; }
    if (s->swr) { swr_free(&s->swr); s->swr = NULL; }
    free(s->acc0); free(s->acc1);
    s->acc0 = NULL; s->acc1 = NULL;
    s->acc_frames = 0; s->acc_cap = 0; s->started = 0; s->first_pts = 0; s->first_set = 0; s->primed = 0;
}

static int aac_acc_append(AacSlot *s, const float *p0, const float *p1, int frames) {
    if (frames <= 0) return 0;
    if (s->acc_frames + frames > s->acc_cap) {
        int cap = s->acc_cap > 0 ? s->acc_cap : 8192;
        while (cap < s->acc_frames + frames) cap *= 2;
        float *n0 = (float *)realloc(s->acc0, (size_t)cap * sizeof(float));
        if (!n0) return -1;
        s->acc0 = n0;
        float *n1 = (float *)realloc(s->acc1, (size_t)cap * sizeof(float));
        if (!n1) return -1;
        s->acc1 = n1; s->acc_cap = cap;
    }
    memcpy(s->acc0 + s->acc_frames, p0, (size_t)frames * sizeof(float));
    memcpy(s->acc1 + s->acc_frames, p1, (size_t)frames * sizeof(float));
    s->acc_frames += frames;
    return 0;
}

static int aac_send_frame(AacSlot *s, const float *p0, const float *p1, int padded) {
    AVFrame *f = av_frame_alloc();
    if (!f) { set_msg("aac av_frame_alloc failed"); return -301; }
    f->format = s->enc->sample_fmt;
    f->nb_samples = s->enc->frame_size;
    av_channel_layout_default(&f->ch_layout, 2);
    f->sample_rate = 48000;
    f->pts = s->next_pts;
    if (!s->first_set) { s->first_pts = f->pts; s->first_set = 1; }
    int ret = av_frame_get_buffer(f, 0);
    if (ret < 0) { set_ff_err(ret, "aac av_frame_get_buffer"); av_frame_free(&f); return ret; }
    int avail = padded ? s->acc_frames : (s->acc_frames < s->enc->frame_size ? s->acc_frames : s->enc->frame_size);
    av_samples_set_silence(f->data, 0, f->nb_samples, 2, f->format);
    if (f->format == AV_SAMPLE_FMT_FLT) {
        float *out = (float *)f->data[0];
        for (int i = 0; i < avail; ++i) { out[2*i] = p0[i]; out[2*i+1] = p1[i]; }
    } else {
        memcpy(f->data[0], p0, (size_t)avail * sizeof(float));
        memcpy(f->data[1], p1, (size_t)avail * sizeof(float));
    }
    ret = avcodec_send_frame(s->enc, f);
    av_frame_free(&f);
    if (ret < 0) { set_ff_err(ret, "aac avcodec_send_frame"); return ret; }
    s->next_pts += s->enc->frame_size;
    return 0;
}

int32_t bloop_aac_open(int32_t slot, int32_t src_rate, int32_t src_ch, int32_t bitrate) {
    g_err[0] = 0;
    if (slot < 0 || slot > 3) { set_msg("aac slot out of range"); return -302; }
    AacSlot *s = &g_aac[slot];
    aac_free_slot(s);
    if (slot == 3) {
        memset(mix_pcm, 0, sizeof(mix_pcm));
        mix_cursor = -1;
    }
    if (!audio_codec) {
        s->enc = open_preferred_audio_codec(bitrate);
        if (s->enc) audio_codec = s->enc->codec;
    } else s->enc = open_audio_codec(audio_codec, bitrate);
    if (!s->enc) { set_msg("audio encoder unavailable"); return -303; }
    int ret;
    AVChannelLayout in_layout;
    av_channel_layout_default(&in_layout, src_ch > 0 ? src_ch : 2);
    AVChannelLayout out_layout;
    av_channel_layout_default(&out_layout, 2);
    ret = swr_alloc_set_opts2(&s->swr, &out_layout, AV_SAMPLE_FMT_FLTP, 48000, &in_layout, AV_SAMPLE_FMT_S16, src_rate > 0 ? src_rate : 48000, 0, NULL);
    av_channel_layout_uninit(&in_layout);
    av_channel_layout_uninit(&out_layout);
    if (ret < 0 || !s->swr || swr_init(s->swr) < 0) { set_ff_err(ret < 0 ? ret : -305, "swr_init aac"); aac_free_slot(s); return ret < 0 ? ret : -305; }
    s->pkt = av_packet_alloc();
    if (!s->pkt) { aac_free_slot(s); set_msg("aac av_packet_alloc failed"); return -306; }
    return 0;
}

int32_t bloop_aac_send(int32_t slot, const uint8_t *pcm, size_t pcm_len, int32_t frames, int64_t pts48k) {
    if (slot < 0 || slot > 3) return -302;
    AacSlot *s = &g_aac[slot];
    if (!s->enc || !s->swr) { set_msg("aac not open"); return -307; }
    if (!s->started) {
        s->next_pts = pts48k;
        s->started = 1;
    } else {
        int64_t expected = s->next_pts + s->acc_frames;
        int64_t gap = pts48k - expected;
        if (gap > 240 || gap < -240) s->next_pts += gap;
    }
    int out_cap = swr_get_out_samples(s->swr, frames);
    if (out_cap < s->enc->frame_size) out_cap = s->enc->frame_size;
    float *o0 = (float *)malloc((size_t)out_cap * sizeof(float));
    float *o1 = (float *)malloc((size_t)out_cap * sizeof(float));
    if (!o0 || !o1) { free(o0); free(o1); set_msg("aac malloc failed"); return -308; }
    uint8_t *outs[2] = {(uint8_t *)o0, (uint8_t *)o1};
    const uint8_t *in_ptr = pcm;
    int got = swr_convert(s->swr, outs, out_cap, &in_ptr, frames);
    (void)pcm_len;
    if (got < 0) { free(o0); free(o1); set_ff_err(got, "swr_convert aac"); return got; }
    if (slot != 3 && g_aac[3].enc) {
        int64_t start = s->next_pts + s->acc_frames;
        if (mix_cursor < 0) mix_cursor = start;
        for (int i = 0; i < got; i++) {
            int64_t t = start + i;
            if (t < mix_cursor || t >= mix_cursor + MIX_CAP) continue;
            mix_pcm[t % MIX_CAP][0] += o0[i];
            mix_pcm[t % MIX_CAP][1] += o1[i];
        }
    }
    int ret = aac_acc_append(s, o0, o1, got);
    free(o0); free(o1);
    if (ret < 0) { set_msg("aac accumulator grow failed"); return -309; }
    // Drain one frame per receive so long WASAPI bursts cannot overrun the codec.
    return 0;
}

int32_t bloop_mix_step(int64_t until) {
    AacSlot *s = &g_aac[3];
    if (!s->enc || mix_cursor < 0 || until < mix_cursor + s->enc->frame_size) return 0;
    if (until - mix_cursor >= MIX_CAP) {
        memset(mix_pcm, 0, sizeof(mix_pcm));
        mix_cursor = until;
        return 0;
    }
    float left[1152], right[1152];
    for (int i = 0; i < s->enc->frame_size; i++) {
        float *pair = mix_pcm[(mix_cursor + i) % MIX_CAP];
        left[i] = av_clipf(pair[0], -1.f, 1.f);
        right[i] = av_clipf(pair[1], -1.f, 1.f);
        pair[0] = pair[1] = 0;
    }
    s->started = 1;
    s->next_pts = mix_cursor;
    s->acc_frames = s->enc->frame_size;
    int rc = aac_send_frame(s, left, right, 0);
    s->acc_frames = 0;
    mix_cursor += s->enc->frame_size;
    return rc < 0 ? rc : 1;
}

static void aac_write_meta(AacSlot *s, uint8_t *meta, size_t cap, AVPacket *pkt) {
    if (cap < 32) return;
    int64_t pts = pkt->pts != AV_NOPTS_VALUE ? pkt->pts : s->pending_pts;
    int64_t dts = pkt->dts != AV_NOPTS_VALUE ? pkt->dts : pts;
    // Keep the first Opus packet inside the replay timeline. OpusHead carries pre-skip.
    if (s->enc->codec_id == AV_CODEC_ID_OPUS) {
        pts += s->enc->initial_padding;
        dts += s->enc->initial_padding;
    }
    int64_t dur = pkt->duration > 0 ? pkt->duration : s->enc->frame_size;
    put_i64(meta, 0, pts);
    put_i64(meta, 8, dts);
    put_i64(meta, 16, dur);
    put_i32(meta, 24, (pkt->flags & AV_PKT_FLAG_KEY) ? 1 : 0);
    put_i32(meta, 28, pkt->size);
}

int32_t bloop_aac_recv(int32_t slot, uint8_t *meta, size_t meta_cap, uint8_t *data, size_t data_cap) {
    if (slot < 0 || slot > 3) return -302;
    AacSlot *s = &g_aac[slot];
    if (!s->enc) { set_msg("aac not open"); return -310; }
    if (s->pending) {
        aac_write_meta(s, meta, meta_cap, s->pending);
        if (data_cap < (size_t)s->pending->size) return -2000;
        memcpy(data, s->pending->data, (size_t)s->pending->size);
        int size = s->pending->size;
        av_packet_free(&s->pending);
        return size;
    }
    if (!s->pkt) s->pkt = av_packet_alloc();
    int ret = 0;
    for (;;) {
        ret = avcodec_receive_packet(s->enc, s->pkt);
        if (ret == AVERROR(EAGAIN)) {
            if (s->acc_frames < s->enc->frame_size) return 0;
            int sent = aac_send_frame(s, s->acc0, s->acc1, 0);
            if (sent < 0) return sent;
            s->acc_frames -= s->enc->frame_size;
            memmove(s->acc0, s->acc0 + s->enc->frame_size, s->acc_frames * sizeof(float));
            memmove(s->acc1, s->acc1 + s->enc->frame_size, s->acc_frames * sizeof(float));
            continue;
        }
        if (ret == AVERROR_EOF) return -1;
        if (ret < 0) { set_ff_err(ret, "aac avcodec_receive_packet"); return ret; }
        if (!s->primed) {
            s->primed = 1;
            if (s->enc->codec_id == AV_CODEC_ID_AAC && s->first_set && s->pkt->pts < s->first_pts - 512) {
                av_packet_unref(s->pkt);
                continue;
            }
        }
        break;
    }
    s->pending_pts = s->pkt->pts;
    aac_write_meta(s, meta, meta_cap, s->pkt);
    if (data_cap < (size_t)s->pkt->size) {
        s->pending = av_packet_clone(s->pkt);
        av_packet_unref(s->pkt);
        set_msg("aac packet larger than caller buffer; retry with larger buffer");
        return -2000;
    }
    memcpy(data, s->pkt->data, (size_t)s->pkt->size);
    int size = s->pkt->size;
    av_packet_unref(s->pkt);
    return size;
}

int32_t bloop_aac_flush(int32_t slot) {
    if (slot < 0 || slot > 3) return -302;
    AacSlot *s = &g_aac[slot];
    if (!s->enc || !s->swr) return -311;
    float *o0 = (float *)malloc((size_t)8192 * sizeof(float));
    float *o1 = (float *)malloc((size_t)8192 * sizeof(float));
    if (!o0 || !o1) { free(o0); free(o1); return -308; }
    uint8_t *outs[2] = {(uint8_t *)o0, (uint8_t *)o1};
    for (int i = 0; i < 64; i++) {
        int got = swr_convert(s->swr, outs, 8192, NULL, 0);
        if (got <= 0) break;
        if (aac_acc_append(s, o0, o1, got) < 0) break;
    }
    free(o0); free(o1);
    while (s->acc_frames >= s->enc->frame_size) {
        int ret = aac_send_frame(s, s->acc0, s->acc1, 0);
        if (ret < 0) return ret;
        memmove(s->acc0, s->acc0 + s->enc->frame_size, (size_t)(s->acc_frames - s->enc->frame_size) * sizeof(float));
        memmove(s->acc1, s->acc1 + s->enc->frame_size, (size_t)(s->acc_frames - s->enc->frame_size) * sizeof(float));
        s->acc_frames -= s->enc->frame_size;
    }
    if (s->acc_frames > 0) {
        int ret = aac_send_frame(s, s->acc0, s->acc1, 1);
        if (ret < 0) return ret;
        s->acc_frames = 0;
    }
    int ret = avcodec_send_frame(s->enc, NULL);
    if (ret < 0) set_ff_err(ret, "aac flush send NULL");
    return ret;
}

int32_t bloop_aac_close(int32_t slot) {
    if (slot < 0 || slot > 3) return -302;
    aac_free_slot(&g_aac[slot]);
    return 0;
}

int32_t bloop_write_jpeg(const uint8_t *path, size_t path_len, const uint8_t *src, size_t src_len, int32_t w, int32_t h, int32_t quality) {
    g_err[0] = 0;
    w &= ~1;
    h &= ~1;
    if (w <= 0 || h <= 0 || src_len < (size_t)w * (size_t)h * 4) { set_msg("write_jpeg bad input"); return -401; }
    char pathbuf[1024];
    if (copy_bytes(path, path_len, pathbuf, sizeof(pathbuf)) < 0) return -402;
    const AVCodec *codec = avcodec_find_encoder(AV_CODEC_ID_MJPEG);
    if (!codec) { set_msg("mjpeg encoder not found"); return -404; }
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    if (!ctx) { set_msg("mjpeg alloc failed"); return -405; }
    ctx->width = w;
    ctx->height = h;
    ctx->pix_fmt = AV_PIX_FMT_YUVJ420P;
    ctx->time_base = (AVRational){1, 30};
    ctx->flags |= AV_CODEC_FLAG_QSCALE;
    int ret = avcodec_open2(ctx, codec, NULL);
    if (ret < 0) { set_ff_err(ret, "mjpeg open"); avcodec_free_context(&ctx); return ret; }
    AVFrame *f = av_frame_alloc();
    if (!f) { avcodec_free_context(&ctx); set_msg("jpeg frame alloc failed"); return -406; }
    f->format = AV_PIX_FMT_YUVJ420P;
    f->width = w;
    f->height = h;
    f->pts = 0;
    f->quality = (quality < 1 ? 3 : quality > 31 ? 31 : quality) * 256;
    ret = av_frame_get_buffer(f, 0);
    if (ret < 0) { set_ff_err(ret, "jpeg frame buffer"); av_frame_free(&f); avcodec_free_context(&ctx); return ret; }
    for (int32_t row = 0; row < h; row++) {
        const uint8_t *sp = src + (size_t)row * (size_t)w * 4;
        uint8_t *dp = f->data[0] + (size_t)row * (size_t)f->linesize[0];
        for (int32_t x = 0; x < w; x++) {
            const uint8_t *p = sp + (size_t)x * 4;
            dp[x] = (uint8_t)clip8((66 * p[2] + 129 * p[1] + 25 * p[0] + 128) >> 8);
        }
    }
    for (int32_t row = 0; row < h; row += 2) {
        uint8_t *up = f->data[1] + (size_t)(row / 2) * (size_t)f->linesize[1];
        uint8_t *vp = f->data[2] + (size_t)(row / 2) * (size_t)f->linesize[2];
        for (int32_t x = 0; x < w; x += 2) {
            int rs = 0, gs = 0, bs = 0;
            for (int dy = 0; dy < 2; dy++) {
                const uint8_t *sp = src + (size_t)(row + dy) * (size_t)w * 4 + (size_t)x * 4;
                rs += sp[2] + sp[6];
                gs += sp[1] + sp[5];
                bs += sp[0] + sp[4];
            }
            int r = rs >> 2, g = gs >> 2, b = bs >> 2;
            up[x / 2] = (uint8_t)clip8(128 + ((-38 * r - 74 * g + 112 * b + 128) >> 8));
            vp[x / 2] = (uint8_t)clip8(128 + ((112 * r - 94 * g - 18 * b + 128) >> 8));
        }
    }
    ret = avcodec_send_frame(ctx, f);
    av_frame_free(&f);
    AVPacket *pkt = av_packet_alloc();
    int wrc = pkt ? ret : AVERROR(ENOMEM);
    if (ret == 0 && pkt) {
        ret = avcodec_receive_packet(ctx, pkt);
        if (ret == 0) {
            wchar_t wpath[1024];
            if (utf8_to_wide(path, path_len, wpath, 1024) < 0) {
                wrc = -407;
            } else {
                HANDLE hf = CreateFileW(wpath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
                if (hf == INVALID_HANDLE_VALUE) {
                    wrc = -408;
                } else {
                    DWORD wrote = 0;
                    WriteFile(hf, pkt->data, (DWORD)pkt->size, &wrote, NULL);
                    CloseHandle(hf);
                    wrc = wrote == (DWORD)pkt->size ? 0 : -409;
                }
            }
        } else {
            set_ff_err(ret, "mjpeg receive");
            wrc = ret;
        }
    }
    if (pkt) av_packet_free(&pkt);
    avcodec_free_context(&ctx);
    return wrc;
}
