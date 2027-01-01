# Bloop 0.1.0

Continuous replay, recording and screenshots for Windows x64, developed by [@nathwn12](https://github.com/nathwn12).

![Bloop main window](docs/screenshot.png)

![Bloop About panel](docs/about.png)

The integrated native top bar (default Win32 caption removed, 36 px brand row + 30 px flat menubar) carries the Bloop icon, the Cinzel Bold wordmark, a clickable `v0.1.0` version pill, custom minimize/maximize/close buttons, and a File / Action / View / Help menubar wired to real actions. The version pill and Help > About open the dark branded About panel. Closing the window keeps replay active; use the tray menu to reopen settings or quit.

## Install and usage

Two equivalent editions are published in `%USERPROFILE%\Desktop\bloop\`:

- **Installer (`bloop-setup.exe`)** — per-user install to `%LOCALAPPDATA%\Programs\Bloop` with Desktop and Start Menu shortcuts, autostart migration, and an uninstaller that preserves recordings, settings and the runtime cache. Re-running the installer over an existing installation replaces the executable and recreates shortcuts cleanly.
- **Portable (`bloop.exe`)** — run directly from any folder. First launch provisions the bundled, hash-verified FFmpeg runtime into `%LOCALAPPDATA%\Bloop\Blood-v1\runtime`.

Quit any running Bloop instance from the tray before installing, updating or uninstalling (single-instance mutex `BloopSingleInstance`).

Complete first-run setup (save folder, hotkeys, theme, audio mode). Default hotkeys: `Ctrl+F9` Screenshot, `Ctrl+F10` Record (toggle), `Ctrl+F12` Clip. If a button shows `(unset)`, clicking it sets that shortcut instead of performing the action (press the key combo, or Esc to cancel); once set, clicking performs the action. Replay starts automatically once capture is ready; the tray menu and the File menu also offer Screenshot, Record, Clip and Quit. Advanced settings expose resolution (Native/720p/1080p/1440p), FPS (30/60), bitrate (0 = auto), encoder preset, hotkeys, game mode, autostart and theme.

## Hardware and media

Video selection enumerates all physical DXGI adapters (discrete GPUs, APUs and integrated graphics, excluding software adapters) and binds the best-capable encoder to a specific GPU: AV1, then HEVC, then H.264 via AMD AMF, NVIDIA NVENC or Intel QSV. Automatic bitrate scales with encoded pixel count, frame rate and codec; resolution presets preserve aspect ratio. MP4 uses hybrid fragmentation when supported and fragmented MP4 otherwise. There is no CPU software video encoder fallback.

One uniform audio setting applies to all tracks: 128 kb/s target (Opus VBR), 48 kHz stereo, with AAC, MP3 and PCM fallback. Track 1 is the playback mix and the microphone is always on as a separate track; game mode switches from mic + all PC audio to mic + Discord + game. Separate tracks increase file size.

## Requirements

- Windows 10 22H2 or newer (x64).
- A GPU with hardware video encoding (AMD AMF, NVIDIA NVENC or Intel QSV).

## Attribution and licenses

- **Bloop** — MIT License, Copyright (c) 2026 nathwn12 ([LICENSE](LICENSE)).
- **Blood** (UI/toolchain) — MIT License, Copyright (c) 2026 Anomaly ([BLOOD-LICENSE.txt](BLOOD-LICENSE.txt)).
- **Cinzel Bold** (wordmark font) — SIL Open Font License 1.1 ([assets/fonts/Cinzel-OFL.txt](assets/fonts/Cinzel-OFL.txt)).
- **FFmpeg** shared libraries (bundled, LGPL v3 or later) — [runtime/LICENSE.txt](runtime/LICENSE.txt); see [ffmpeg.org/legal.html](https://ffmpeg.org/legal.html) for the notices and source/configure offer corresponding to pinned build `n9.1-70-g8012bd6348` ([source](https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/tag/latest)).

License texts for all four are distributed alongside the portable executable (under `%LOCALAPPDATA%\Bloop\Blood-v1\licenses`) and in the installer's `licenses` folder.

See [build instructions](PUBLISH.md) and the [release checklist](RELEASE.md).
