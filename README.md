<!-- readme-kit:begin hero -->
<div align="center">

<img src="assets/bloop-banner.png" alt="Bloop banner — continuous replay, recording and screenshots for Windows" width="960">

<h1>Bloop</h1>

**A Windows screen recorder with continuous replay, manual recording and screenshots — press a hotkey, keep the moment.**

![Version](https://img.shields.io/badge/version-v0.1.2-F9726E) ![Platform](https://img.shields.io/badge/Windows-10%2022H2%2B%20x64-170F12) ![License](https://img.shields.io/badge/license-MIT-FFF0EA) ![Encoder](https://img.shields.io/badge/video-hardware%20GPU%20required-F9726E)

[Use it](#use-it) • [Configure it](#configure-it) • [Build it](#build-it) • [Licenses](#licenses)

</div>
<!-- readme-kit:end hero -->

**Current source version: 0.1.2 — local release candidate, not published yet.** The latest published release is [v0.1.1](https://github.com/nathwn12/bloop/releases/tag/v0.1.1) (2027-01-02); [v0.1.0](https://github.com/nathwn12/bloop/releases/tag/v0.1.0) (2027-01-01) remains the prior published release. See [docs/RELEASE-NOTES.md](docs/RELEASE-NOTES.md) for measured artifacts and [docs/RELEASE.md](docs/RELEASE.md) for the release checklist.

## Route to what you need

| You want to… | Go to |
| --- | --- |
| **Run Bloop today** | [Use it](#use-it), [Editions](#editions), [Hotkeys](#hotkeys), [Top bar and tray](#top-bar-and-tray) |
| **Tune capture, codecs or hotkeys** | [Configure it](#configure-it), [Video](#video), [Audio](#audio), [Offline runtime](#offline-runtime) |
| **Build, test or audit from source** | [Build it](#build-it), [packaging/](packaging), [docs/PUBLISH.md](docs/PUBLISH.md), [docs/RELEASE.md](docs/RELEASE.md), [AGENTS.md](AGENTS.md) |
| **Find the layout and licenses** | [Repository layout](#repository-layout), [Licenses](#licenses) |

## Use it

Bloop is a Windows x64 tray screen recorder with three core actions:

- **Screenshot** — saves an immediate PNG or JPG capture.
- **Record / Stop** — records the screen and audio to an MP4 file.
- **Clip** — saves the last configured seconds of the continuous replay buffer as an MP4 file.

Replay starts automatically when capture and a hardware encoder are ready. Closing the main window hides it in the tray while replay stays active, unless the tray is unavailable.

### Editions

Both editions are built from the same validated portable executable and the same shared settings and runtime:

| Edition | File | How it works |
| --- | --- | --- |
| **Installer** | `bloop-setup.exe` | Per-user install to `%LOCALAPPDATA%\Programs\Bloop` with Desktop and Start Menu shortcuts. Re-running replaces `bloop.exe` and recreates shortcuts. Uninstall removes only the installed copy's shortcuts and own `HKCU\...\Run\Bloop` autostart value; recordings, settings and runtime cache survive. |
| **Portable** | `bloop.exe` | Run from any folder. On launch it extracts/matches the embedded FFmpeg runtime and license notices under `%LOCALAPPDATA%\Bloop\Blood-v1` and shares that cache with other copies. |

**Before install, update or uninstall:** quit any running Bloop from the tray. The `BloopSingleInstance` mutex blocks install, update and other UI instances while it runs.

**First run:** complete setup (theme, hotkeys and save folder, then game mode and autostart). Default save folder is the Desktop if writable, otherwise Downloads; pick any writable folder in setup or Advanced. Close the window to hide in the tray.

<p align="center"><strong>Initial setup</strong> — three steps: theme, hotkeys and save folder, game mode and autostart.</p>

<p align="center"><img src="docs/setup.png" width="440" alt="Bloop initial setup"></p>

<p align="center"><strong>Main window</strong> — actions, clip length and live replay status.</p>

<p align="center"><img src="docs/screenshot.png" width="440" alt="Bloop main window"></p>

### Hotkeys

| Action | Default | Unset button behavior |
| --- | --- | --- |
| **Screenshot** | `Ctrl+F9` | Clicking `Screenshot · Set shortcut…` enters key capture instead of taking a screenshot. |
| **Record / Stop** | `Ctrl+F10` | Clicking `Record · Set shortcut…` enters key capture instead of recording. |
| **Clip** | `Ctrl+F12` | Clicking `Clip · Set shortcut…` enters key capture instead of saving a clip. |

Press the key combination to save it, or **Esc** to cancel. Shortcuts must be unique across Bloop's three actions and registrable with Windows; a rejected shortcut keeps the previous one. The tray menu also offers Open, Screenshot, Record / Stop, Clip and Quit.

### Top bar and tray

- **Native top bar:** the default Win32 caption is replaced by one 36 px brand row with the Bloop icon, Cinzel Bold wordmark, a clickable `v0.1.2` version pill that opens About, and native minimize, maximize and close buttons. Bloop keeps compact buttons and has no top menu bar.
- **Tray:** right-click for Open, Screenshot, Record / Stop, Clip and Quit; left-click or double-click opens the window. Closing the window hides it in the tray while replay continues.

## Configure it

Advanced settings expose resolution (**Native / 720p / 1080p / 1440p**, aspect-preserving), FPS (**30 / 60**), bitrate (**0 = auto**), encoder preset, shortcut capture, game mode, autostart, screenshot format (**PNG / JPG**), save folder, theme (**Dark / Light**) and `Redo setup`.

Settings live in `bloop-settings.json` under `%LOCALAPPDATA%\Bloop\Blood-v1`. A valid legacy `settings.json` in the same folder is migrated on the next save; corrupt or foreign-looking settings files fall back to defaults with a notice, and saving replaces a corrupt Bloop settings file with valid JSON. The runtime and licenses share the same folder.

### Video

| Item | Policy |
| --- | --- |
| **Adapter selection** | Enumerate physical DXGI adapters, exclude software and remote adapters, rank by class, generation and attached outputs; prefer the capture vendor within each codec tier |
| **Codec order** | AV1 → HEVC → H.264 |
| **Encoders** | AMD AMF, NVIDIA NVENC, Intel QSV — bound to a specific adapter index |
| **Auto bitrate** | `8 Mbps × (width × height × fps) / (1920 × 1080 × 30)`, scaled by codec efficiency (AV1 60%, HEVC 80%, H.264 100%), clamped to 1–60 Mbps |
| **Manual bitrate** | A non-zero Mbps value in Advanced overrides auto (up to 2147 Mbps) |
| **Resolution / FPS** | Native, 720p, 1080p, 1440p (aspect-preserving, even dimensions); 30 or 60 fps |
| **Tuning** | RDNA4 preset and peak-constrained VBR tuning on matched AMD adapters with Auto preset, auto bitrate, and `pixels × fps ≤ 297,216,000` |
| **Container** | Hybrid-fragmented MP4 where supported; fragmented MP4 fallback (`frag_keyframe+empty_moov+default_base_moof+delay_moov`). MP4 only; MKV was removed |
| **CPU fallback** | None — recording and replay require a supported hardware video encoder |

### Audio

| Item | Policy |
| --- | --- |
| **One uniform setting (all tracks)** | 128 kb/s target, 48 kHz stereo |
| **Codec preference** | `libopus` (VBR) → AAC → MP3 → PCM_F32LE, gated by MP4 muxer support |
| **Tracks** | Playback mix (`Mix`), `Microphone` (always on as a separate track), and `System` audio; game mode uses `Mix`, `Microphone`, `Discord` and `Game` |
| **Game mode** | Off: mic + all PC audio. On: mic + Discord + game (process loopback with Discord and foreground-game detection) |

Separate audio tracks increase output file size.

### Replay buffer and clip length

The replay packet ring is sized automatically from system RAM: 256–2048 MiB (one sixteenth of total physical RAM, constrained by available memory). The effective clip length is the configured positive whole number of seconds, bounded by what the ring can hold at the active bitrate and audio budget. The UI shows `Memory holds about N seconds` when the ring is the limit.

### Offline runtime

Bloop embeds its five pinned FFmpeg LGPL shared DLLs (`avcodec-63.dll`, `avformat-63.dll`, `avutil-61.dll`, `swscale-10.dll`, `swresample-7.dll`), the FFmpeg license text and its six license notices. Each launch compares the embedded files with `%LOCALAPPDATA%\Bloop\Blood-v1\runtime` and repairs missing, corrupt or redirected files from the executable; no network access is needed. The manifest pins SHA-256 digests, and `--probe` verifies the extracted files and reports `verify_ok=true all 6 files sha256 verified`. Use **Repair media files** in the UI or restart Bloop if runtime initialization fails.

Pinned FFmpeg build: `n9.1-70-g8012bd6348` (LGPL v3+ shared libraries; source and relinking details in [FFmpeg-NOTICE.md](FFmpeg-NOTICE.md)).

## Requirements

- **Windows 10 22H2 or newer, or Windows 11 (x64).**
- **A GPU with a supported hardware video encoder:** AMD AMF, NVIDIA NVENC or Intel QSV.
- **Write access** to the shared data folder `%LOCALAPPDATA%\Bloop\Blood-v1` and a writable save folder.

## Honest limitations

- Both `bloop.exe` and `bloop-setup.exe` are unsigned (`NotSigned`); Windows SmartScreen may warn on first run.
- **Verified encoding evidence is AMD AMF only.** NVIDIA NVENC, Intel QSV, APU and hybrid-laptop adapter-binding paths are implemented but not hardware-validated; no verification claims are made for those vendors.
- No CPU software video encoder fallback: recording and replay fail to start on systems without a working supported hardware encoder.
- On hybrid laptops, encoder vendor preference follows the DXGI capture adapter rather than a user-selected GPU.
- Opus VBR targeting 128 kb/s typically measures about 85–135 kb/s depending on signal.
- The first Mix audio track ends roughly 90–145 ms before the video track (tail silence).
- A benign `[libopus] 1 frames left in queue` stderr warning can appear on buffering shutdown.
- Short proof files (under about 3 s) may lack a `moof` atom; they still decode cleanly.

## Build it

From the repository root in PowerShell with Windows x64, **Blood 0.0.30**, **Python 3**, **LLVM** with the Windows SDK (clang), **Inno Setup 7.1.1**, and the vendored FFmpeg headers/import libraries/runtime kept together:

```powershell
blood check
blood lint
blood test
python -B packaging/check_repo.py
node readme-kit/readme-kit.mjs lint .
python -B packaging/build-portable.py
& "${env:ProgramFiles}\Inno Setup 7\ISCC.exe" "/DPayload=$HOME/Desktop/bloop/bloop.exe" "/O$HOME/Desktop/bloop" packaging/bloop.iss
```

**Stop on any failure.** Both editions land in `%USERPROFILE%\Desktop\bloop\`; set `BLOOP_BUILD_TEMP` to override the build scratch location. `packaging/build-portable.py` validates the GUI subsystem, icon, fixed VERSIONINFO, runtime extraction/repair and all six notices before atomically replacing `bloop.exe`. For a local release candidate without touching the Desktop or autostart, pass `--out DIR` (for example `python -B packaging/build-portable.py --out "$HOME\bloop-candidate"`) and point ISCC's `/DPayload` and `/O` at that folder.

Version is a single source of truth in `package.blood`: `packaging/build-portable.py` verifies it against `packaging/bloop.iss` and `main.blood` and regenerates `native\version.h` before compiling native code. `blood test` currently covers 27 unit tests (migration, hotkey parsing, GPU classification/ranking, encoding policy, buffer math and UI text/frame helpers).

Headless fixture screenshots are reproducible with `tools/shot.ps1 -Exe <candidate>\bloop.exe -Out docs`; it captures only Bloop's own offscreen fixture window and never the surrounding desktop.

See [docs/PUBLISH.md](docs/PUBLISH.md) for the build procedure, [docs/RELEASE.md](docs/RELEASE.md) for the release checklist and measured candidates, [docs/RELEASE-NOTES.md](docs/RELEASE-NOTES.md) for release notes, and [AGENTS.md](AGENTS.md) for repository rules. Agent workflow notes live in [skills/bloop/SKILL.md](skills/bloop/SKILL.md).

### Diagnostics

`bloop.exe` accepts these build/proof switches before normal UI startup:

| Command | Purpose |
| --- | --- |
| `--tray` | Start hidden in the tray when the tray helper is available |
| `--probe` | Provision/verify the embedded runtime and print `runtime_ok`, `verify_ok`, AMF existence, hybrid support and RAM cap |
| `--shot-dir DIR [setup]` | Render the offscreen UI fixture and write `screenshot.png` or `setup.png` into DIR |
| `--proof-shot OUT` / `--proof-jpg OUT` | Capture one screenshot into OUT (JPG needs the runtime) |
| `--proof-record OUT [SECS]` / `--proof-record-game OUT [SECS]` | Record a short hardware-encoded proof clip into OUT |
| `--proof-replay OUT [BUFFERSECS] [DUR]` / `--proof-replay300 OUT` | Buffer replay and save a clip into OUT |

Proof modes require a working capture device and hardware encoder and are intended for test machines.

## Repository layout

| Path | Contents |
| --- | --- |
| `main.blood`, `src/` | Blood application, UI, settings, capture/encode pipeline, provisioning and tests |
| `native/` | Native C FFI for capture, WASAPI audio, FFmpeg encoding/muxing, tray, provisioning, chrome and screenshots |
| `packaging/` | `build-portable.py`, `bloop.iss` installer script and `check_repo.py` consistency gate |
| `docs/` | Screenshots, `PUBLISH.md`, `RELEASE.md` and `RELEASE-NOTES.md` |
| `runtime/`, `vendor/ffmpeg/` | Pinned FFmpeg shared runtime (with license) and FFmpeg headers/import libraries |
| `readme-kit/`, `.github/workflows/` | Canonical README hero/lint tooling and CI checks |
| `skills/bloop/` | Repo-local agent skill for building and maintaining Bloop |
| `assets/`, `tools/` | Banner, Cinzel font/license and PowerShell fixture capture helper |

## Licenses

| Component | License | Notice |
| --- | --- | --- |
| **Bloop** | MIT, Copyright (c) 2026 nathwn12 | [LICENSE](LICENSE) |
| **Blood** (UI/toolchain) | MIT, Copyright (c) 2026 Anomaly | [BLOOD-LICENSE.txt](BLOOD-LICENSE.txt) |
| **Cinzel Bold** (wordmark) | SIL Open Font License 1.1 | [assets/fonts/Cinzel-OFL.txt](assets/fonts/Cinzel-OFL.txt) |
| **FFmpeg** shared libraries | LGPL v3 or later | [runtime/LICENSE.txt](runtime/LICENSE.txt) |
| **FFmpeg** GPLv3 compliance text | GPLv3 (§4(b)) | [GPLv3.txt](GPLv3.txt) |
| **FFmpeg** attribution and source offer | Notice | [FFmpeg-NOTICE.md](FFmpeg-NOTICE.md) |

Bloop 0.1.1 and the 0.1.2 candidate embed all six notices: portable extracts them to `%LOCALAPPDATA%\Bloop\Blood-v1\licenses`; the installer places them in `{app}\licenses`. Published v0.1.0 binaries shipped only the original four notices. [GPLv3.txt](GPLv3.txt) (§4(b)) and [FFmpeg-NOTICE.md](FFmpeg-NOTICE.md) provide the GPLv3 text, prominent FFmpeg attribution, exact configure line, three-year written source offer and relinking guidance for FFmpeg `n9.1-70-g8012bd6348`; see [ffmpeg.org/legal.html](https://ffmpeg.org/legal.html).

Developed by [@nathwn12](https://github.com/nathwn12).
