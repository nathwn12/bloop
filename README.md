# Bloop

Windows x64 tray recorder with continuous replay, recording and screenshots. Use the tray menu to open settings or quit. Closing the window keeps replay active.

Hardware video selection enumerates all physical DXGI adapters (discrete GPUs, APUs and integrated graphics, excluding software adapters) and binds the best-capable encoder to a specific GPU: AV1, then HEVC, then H.264 via AMD AMF, NVIDIA NVENC or Intel QSV. Automatic bitrate scales with encoded pixel count, frame rate and codec. Resolution presets preserve aspect ratio.

MP4 uses hybrid fragmentation when supported and fragmented MP4 otherwise. The first audio track is the playback mix. All audio tracks use one uniform setting: 128 kb/s, 48 kHz stereo. Opus is preferred where MP4 supports it, with AAC, MP3 and PCM fallback. Separate tracks increase total file size.

Requires Windows 10 22H2 or newer (x64) and a GPU with hardware video encoding. Bundled FFmpeg shared libraries are LGPL v3 or later (`runtime/LICENSE.txt`); see [ffmpeg.org/legal.html](https://ffmpeg.org/legal.html) for the exact notices and source/configure offer corresponding to pinned build `n9.1-70-g8012bd6348` ([source](https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/tag/latest)).

Bloop is MIT licensed, Copyright (c) 2026 nathwn12 ([LICENSE](LICENSE)).

See [build instructions](PUBLISH.md).
