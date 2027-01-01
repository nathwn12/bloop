<!-- readme-kit:begin hero -->
<div align="center">

<img src="assets/bloop-banner.png" alt="Bloop banner — continuous replay, recording and screenshots for Windows" width="960">

<h1>Bloop</h1>

**A Windows screen recorder with continuous replay, manual recording and screenshots — press a hotkey, keep the moment.**

![Version](https://img.shields.io/badge/version-v0.1.0-F9726E) ![Platform](https://img.shields.io/badge/Windows-10%2022H2%2B%20x64-170F12) ![License](https://img.shields.io/badge/license-MIT-FFF0EA) ![Encoder](https://img.shields.io/badge/video-hardware%20GPU%20required-F9726E)

[Use it](#use-it) • [Configure it](#configure-it) • [Build it](#build-it) • [Licenses](#licenses)

</div>
<!-- readme-kit:end hero -->

## Route to what you need

| You want to… | Go to |
| --- | --- |
| **Run Bloop today** | [Use it](#use-it), [Editions](#editions), [Hotkeys](#hotkeys) |
| **Tune capture, codecs or hotkeys** | [Configure it](#configure-it), [Video](#video), [Audio](#audio) |
| **Build or audit from source** | [Build it](#build-it), [PUBLISH.md](PUBLISH.md), [RELEASE.md](RELEASE.md) |

## Use it

### Editions

**Two equivalent editions**, both placed in `%USERPROFILE%\Desktop\bloop\`:

| Edition | File | How it works |
| --- | --- | --- |
| **Installer** | `bloop-setup.exe` | Per-user install to `%LOCALAPPDATA%\Programs\Bloop`; Desktop + Start Menu shortcuts, autostart migration, uninstall preserves recordings, settings and runtime cache. Re-running it replaces `bloop.exe` and recreates shortcuts cleanly. |
| **Portable** | `bloop.exe` | Run from any folder. First launch provisions the bundled, SHA-256-verified FFmpeg runtime into `%LOCALAPPDATA%\Bloop\Blood-v1\runtime`. |

**Before install, update or uninstall:** quit any running Bloop from the tray. The `BloopSingleInstance` mutex blocks install while it runs.

**First run:** complete setup (save folder, hotkeys, theme, audio mode). Replay starts automatically once capture is ready, and closing the window keeps replay running.

<p align="center"><strong>Initial setup</strong> - three short steps: theme, hotkeys and save folder, game mode and autostart.</p>

<p align="center"><img src="docs/setup.png" width="440" alt="Bloop initial setup"></p>

<p align="center"><strong>Fully set up</strong> - compact action panel, clip length, and live replay status.</p>

<p align="center"><img src="docs/screenshot.png" width="440" alt="Bloop main window"></p>

### Hotkeys

| Action | Default | Unset button behavior |
| --- | --- | --- |
| **Screenshot** | `Ctrl+F9` | Clicking `Screenshot · Set shortcut…` enters key capture instead of taking a screenshot. |
| **Record / Stop** | `Ctrl+F10` | Clicking `Record · Set shortcut…` enters key capture instead of recording. |
| **Save clip** | `Ctrl+F12` | Clicking `Clip · Set shortcut…` enters key capture instead of saving a clip. |

Press the key combo to save it, or **Esc** to cancel. Once set, clicking the button performs the action. The tray menu also offers Screenshot, Record, Clip and Quit.

### Top bar and tray

- **Native top bar:** default Win32 caption removed; one 36 px brand row with the Bloop icon, Cinzel Bold wordmark, a clickable `v0.1.0` version pill (opens About), and native caption buttons. Bloop keeps its own compact, non-stretched buttons — no top-nav menubar.
- **Tray:** closing the window hides it in the tray while replay stays active; the tray icon menu opens settings, triggers actions, or quits.

## Configure it

Advanced settings expose resolution (**Native / 720p / 1080p / 1440p**, aspect-preserving), FPS (**30 / 60**), bitrate (**0 = auto**), encoder preset, hotkeys, game mode, autostart and theme. Settings live in `bloop-settings.json` under `%LOCALAPPDATA%\Bloop\Blood-v1` (legacy `settings.json` migrates on save).

### Video

| Item | Policy |
| --- | --- |
| **Adapter selection** | Enumerate physical DXGI adapters (dGPU, APU, iGPU), exclude software, rank capability; prefer capture vendor within each codec tier |
| **Codec order** | AV1 → HEVC → H.264 |
| **Encoders** | AMD AMF, NVIDIA NVENC, Intel QSV — bound to a specific adapter index |
| **Auto bitrate** | `8 Mbps × (width × height × fps) / (1920 × 1080 × 30)`, scaled by codec (AV1 60%, HEVC 80%, H.264 100%), clamped 1–60 Mbps |
| **Manual bitrate** | Non-zero Mbps in Advanced overrides auto |
| **Resolution / FPS** | Native, 720p, 1080p, 1440p (aspect-preserving); 30 or 60 fps |
| **Tuning** | RDNA4 preset and VBR tuning on matched adapter with Auto preset, auto bitrate, `pixels × fps ≤ 297,216,000` |
| **Container** | Hybrid-fragmented MP4; fragmented MP4 fallback (`frag_keyframe+empty_moov+default_base_moof+delay_moov`). No MKV |
| **CPU fallback** | None — hardware video encoding required |

### Audio

| Item | Policy |
| --- | --- |
| **One uniform setting (all tracks)** | 128 kb/s target (Opus VBR), 48 kHz stereo |
| **Codec fallback** | `libopus` (VBR) → AAC → MP3 → PCM_F32LE, gated by MP4 muxer support |
| **Track 1** | Playback mix |
| **Microphone** | Always on, separate track |
| **Game mode** | Off: mic + all PC audio. On: mic + Discord + game |

Separate audio tracks increase output file size.

### Offline runtime self-repair

Bundled FFmpeg `n9.1-70-g8012bd6348` LGPL shared DLLs are SHA-256 verified at startup and repaired if missing or corrupt. Use **Repair media files** in the UI or restart Bloop if media files are reported missing.

## Requirements

- **Windows 10 22H2 or newer (x64).**
- **A GPU with hardware video encoding:** AMD AMF, NVIDIA NVENC or Intel QSV.

## Honest limitations

- Both `bloop.exe` and `bloop-setup.exe` are unsigned (`NotSigned`); Windows SmartScreen may warn on first run.

- Opus VBR targeting 128 kb/s typically measures ~85–135 kb/s depending on signal.
- The first Mix audio track ends roughly 90–145 ms before the video track (tail silence).
- A benign `[libopus] 1 frames left in queue` stderr warning can appear on buffering shutdown.
- Short proof files (<3 s) may lack a `moof` atom; they decode cleanly.
- No CPU software video encoder fallback; encoder vendor preference on hybrid laptops follows the DXGI capture adapter.
- NVIDIA NVENC, Intel QSV and APU paths are implemented but hardware-validated only on AMD AMF so far.

## Build it

From the repository root in PowerShell, with Windows x64, Blood `0.0.30`, Python 3, LLVM with the Windows SDK, Inno Setup `7.1.1`, and pinned FFmpeg headers/import libraries/runtime:

```powershell
blood test
python -B build-portable.py
& "${env:ProgramFiles}\Inno Setup 7\ISCC.exe" "/DPayload=$HOME/Desktop/bloop/bloop.exe" "/O$HOME/Desktop/bloop" bloop.iss
```

**Stop on any failure.** `build-portable.py` validates the icon, GUI subsystem, clean extraction and damaged-runtime repair before replacing the Desktop copy; set `BLOOP_BUILD_TEMP` to override its scratch location. Version is a single source of truth in `package.blood`, checked against `main.blood` and `bloop.iss` and generated into `native/version.h`.

See [PUBLISH.md](PUBLISH.md) for details and [RELEASE.md](RELEASE.md) for the release checklist. Headless fixture screenshots are reproducible with `tools/shot.ps1`.

## Licenses

| Component | License | Notice |
| --- | --- | --- |
| **Bloop** | MIT, Copyright (c) 2026 nathwn12 | [LICENSE](LICENSE) |
| **Blood** (UI/toolchain) | MIT, Copyright (c) 2026 Anomaly | [BLOOD-LICENSE.txt](BLOOD-LICENSE.txt) |
| **Cinzel Bold** (wordmark) | SIL Open Font License 1.1 | [assets/fonts/Cinzel-OFL.txt](assets/fonts/Cinzel-OFL.txt) |
| **FFmpeg** shared libraries | LGPL v3 or later | [runtime/LICENSE.txt](runtime/LICENSE.txt) |
| **FFmpeg** GPLv3 compliance text | GPLv3 (§4(b)) | [GPLv3.txt](GPLv3.txt) |
| **FFmpeg** attribution and source offer | Notice | [FFmpeg-NOTICE.md](FFmpeg-NOTICE.md) |

Six notices are embedded in current source builds: under `%LOCALAPPDATA%\Bloop\Blood-v1\licenses` for portable, and `{app}\licenses` for the installer. The published v0.1.0 binaries ship the original four notices; current source builds include [GPLv3.txt](GPLv3.txt) (§4(b)) and [FFmpeg-NOTICE.md](FFmpeg-NOTICE.md), which provide the GPLv3 text, prominent FFmpeg attribution, exact configure line, three-year written source offer and relinking guidance for FFmpeg `n9.1-70-g8012bd6348`; see [ffmpeg.org/legal.html](https://ffmpeg.org/legal.html).

Developed by [@nathwn12](https://github.com/nathwn12).
