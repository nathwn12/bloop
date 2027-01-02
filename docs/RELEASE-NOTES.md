# Bloop 0.1.2 (local candidate — unpublished)

Windows x64 release candidate prepared 2027-01-02. **This version is not published yet.** The latest published release remains [v0.1.1](https://github.com/nathwn12/bloop/releases/tag/v0.1.1); published v0.1.1 and v0.1.0 notes are preserved below.

## Highlights in 0.1.2

- **Repository cleanup**: installer/build/consistency scripts moved to `packaging/`, release docs and screenshots grouped in `docs/`, repo-local agent guidance added at `skills/bloop/SKILL.md`, and CI renamed/expanded to `.github/workflows/ci.yml` running the README gate plus `packaging/check_repo.py`. GitHub Actions updated to `checkout@v7`, `setup-node@v7` (Node 24) and `setup-python@v7`.
- **Version and packaging**: version bumped to `0.1.2` in `package.blood`, `main.blood`, `packaging/bloop.iss` and generated `native/version.h`. `packaging/build-portable.py` no longer carries an app-version literal, validates fixed VERSIONINFO, and adds `--out DIR` staging so candidates can be built without touching the Desktop, autostart, or live instance. `packaging/bloop.iss` sets `SourceDir=..` and embeds all six notices.
- **Bug fixes**:
  - Status/notice/detail truncation no longer renders the literal text `undefined…`; it now returns a UTF-8-boundary-safe prefix with an ellipsis.
  - Repeated screenshots no longer reuse a stale frame buffer: frame content now requires a fresh captured frame (`have_frame`), so the next screenshot captures again.
  - A corrupt `bloop-settings.json` no longer makes every future save fail; saving replaces a corrupt Bloop settings file atomically while still refusing a foreign file. Legacy `settings.json` migration now detects every persisted field, and invalid persisted values are normalized (fps, replay seconds, preset, bitrate, theme, screenshot format, resolution, container).
  - Autostart detection now matches only the current executable's `--tray` (or legacy quoted) command; another Bloop copy's `Run\Bloop` value is no longer reported as this copy's autostart.
  - Runtime readiness now checks the pinned SHA-256 manifest before reporting ready, in addition to offline extraction/repair.
  - Mux allocation cleans up its output context on early failures so a retry starts cleanly.
- **Tests**: `blood test` now covers 27 tests, including new regressions for ellipsis text, stale-frame rejection, settings normalization/legacy detection and hotkey parsing.
- **Screenshots**: `docs/setup.png` and `docs/screenshot.png` regenerated from the 0.1.2 candidate via `tools/shot.ps1` (headless offscreen fixture); both show the `v0.1.2` version pill.
- Application capture, encoder, container and audio policy is unchanged from 0.1.1: MP4 only, hybrid-fragmented with fragmented fallback, no CPU video fallback, uniform 128 kb/s Opus-first audio policy, and verified encoding evidence remains AMD AMF only.

## Candidate artifacts (measured 2027-01-02, not published)

Staged locally outside the repository; upload only after owner approval. Both files are unsigned (`NotSigned`).

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| `bloop.exe` (portable) | 128146432 | `b65edc55a8485796e1b78aef5028e9be8951375d721ec2e258487a2f41d242e7` |
| `bloop-setup.exe` (installer) | 49561729 | `a1c571671f0b903c35280a53955b72746e25efc17670e12f4630216adf5ed453` |

## Verification status (v0.1.2 candidate)

- `blood check` clean; `blood lint` advice-only (exit 0); `blood test` 27/27 passed; `python -B packaging/check_repo.py` OK (Bloop v0.1.2); `node readme-kit/readme-kit.mjs lint .` PASS (Bloop v0.1.2).
- Portable build validated GUI subsystem, icon, fixed VERSIONINFO `0.1.2.0`, clean runtime extraction, corrupt/missing DLL repair, byte-identical extraction of all six notices, and `--probe` output `verify_ok=true all 6 files sha256 verified` in an isolated profile.
- Installer compiled with Inno Setup 7.1.1 from the validated portable payload; ISCC read all six notice sources; installer VersionInfo is `0.1.2.0`.
- Not run: hardware validation of NVIDIA NVENC, Intel QSV or APU paths (remains open; AMD AMF only), live install/uninstall cycles against the running host, and publication.

## Licenses (0.1.2 candidate)

- The 0.1.2 candidate embeds the same six notices as 0.1.1 in both editions: [LICENSE](../LICENSE), [BLOOD-LICENSE.txt](../BLOOD-LICENSE.txt), [Cinzel-OFL.txt](../assets/fonts/Cinzel-OFL.txt), [FFmpeg-LGPLv3.txt](../runtime/LICENSE.txt), [GPLv3.txt](../GPLv3.txt) and [FFmpeg-NOTICE.md](../FFmpeg-NOTICE.md). Portable extracts them to `%LOCALAPPDATA%\Bloop\Blood-v1\licenses`; installer places them in `{app}\licenses`.
- Published v0.1.0 shipped the original four notices; published v0.1.1 and the 0.1.2 candidate ship all six.

# Bloop 0.1.1

Windows x64 release (`v0.1.1`, published 2027-01-02, https://github.com/nathwn12/bloop/releases/tag/v0.1.1). Published `v0.1.0` notes are preserved below.

## Highlights in 0.1.1

- **Six embedded notices**: both the installer and portable editions now embed [GPLv3.txt](../GPLv3.txt) (§4(b)) and [FFmpeg-NOTICE.md](../FFmpeg-NOTICE.md) alongside `LICENSE`, `BLOOD-LICENSE.txt`, `assets/fonts/Cinzel-OFL.txt`, and `runtime/LICENSE.txt`. Portable first-run extracts all six to `%LOCALAPPDATA%\Bloop\Blood-v1\licenses` (resources 208-213); the installer places all six in `{app}\licenses` (`LICENSE.txt`, `BLOOD-LICENSE.txt`, `Cinzel-OFL.txt`, `FFmpeg-LGPLv3.txt`, `GPLv3.txt`, `FFmpeg-NOTICE.md`).
- Version metadata updated to `0.1.1` across the portable executable, installer, window title/version pill, and About panel. Application behavior, FFmpeg runtime `n9.1-70-g8012bd6348`, and encoding policy are unchanged from `0.1.0`.

## Published artifacts (measured 2027-01-02)

Published as the v0.1.1 release assets; both files match the release digests:

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| `bloop.exe` (portable) | 128145408 | `83eefd5cd63732aa295f47e1a6975d4389224b433445328473e5413c69a4bea3` |
| `bloop-setup.exe` (installer) | 49560913 | `32755baf580a32ef5ba2be8b17febd197577ddeb1da7342115d3120e15244331` |

## Verification status (v0.1.1)

- `blood check` clean; `blood lint` advice-only (exit 0); `blood test` 22/22 passed; `node readme-kit/readme-kit.mjs lint .` PASS (Bloop v0.1.1).
- Portable build validated GUI subsystem, icon, Windows VERSIONINFO `0.1.1.0`, clean runtime extraction, corrupt/missing DLL repair, and byte-identical extraction of all six notices. PE resources 208-213 match the repository files exactly.
- Installer compiled with Inno Setup 7.1.1 from the validated portable payload; the compiler included all six notice sources, and a diagnostic uncompressed build confirmed the exact embedded bytes for all six.
- Implemented but not hardware-validated: NVIDIA NVENC, Intel QSV, and APU encoding paths remain unverified; all verified encoding evidence is AMD AMF only.

## License and redistribution

- Bloop `0.1.1` embeds six notices in both editions: `LICENSE` (Bloop MIT), `BLOOD-LICENSE.txt` (Blood MIT, © 2026 Anomaly), `assets/fonts/Cinzel-OFL.txt` (Cinzel, SIL OFL 1.1), `runtime/LICENSE.txt` (FFmpeg LGPLv3 at commit `8012bd6348`), `GPLv3.txt` (GPLv3 text for FFmpeg LGPLv3 §4(b)), and `FFmpeg-NOTICE.md` (FFmpeg attribution, exact configure line, three-year written source offer, and relinking guidance). Portable extracts them to `%LOCALAPPDATA%\Bloop\Blood-v1\licenses`; installer places them in `{app}\licenses`.
- Published `v0.1.0` binaries shipped the original four notices (`LICENSE`, `BLOOD-LICENSE.txt`, `Cinzel-OFL.txt`, `FFmpeg-LGPLv3.txt`). See the `v0.1.0` section below for its historical measurements.

# Bloop 0.1.0

Windows x64 release (`v0.1.0`, published 2027-01-01).

Bloop is a tray recorder with continuous replay, manual recording, and screenshots. Closing the main window keeps replay active; use the tray menu to open settings or quit.

## Highlights

- **Native top bar**: removes the default Win32 caption and replaces it with a single 36 px brand row (Bloop icon, Cinzel Bold wordmark, clickable `v0.1.0` version pill, native caption buttons), dark DWM/Mica, native drag/resize, window title `Bloop 0.1.0`, and a simple dark About dialog crediting nathwn12, Blood, Cinzel and FFmpeg. Bloop retains its own compact, non-stretched buttons and has no File/Action/View/Help menubar.
- **Continuous replay + Record / Clip / Screenshot** from the tray or configurable hotkeys (`Ctrl+F9` Screenshot, `Ctrl+F10` Record, `Ctrl+F12` Clip). Quit Bloop from the tray before installing, updating, or uninstalling.
- **Hardware video encoding**: enumerates all physical DXGI adapters (discrete GPUs, APUs, integrated graphics; software adapters excluded), ranks capability, and binds a specific GPU to AV1 -> HEVC -> H.264 via AMD AMF, NVIDIA NVENC, or Intel QSV. RDNA4 preset/VBR tuning and aspect-ratio-preserving resolution presets.
- **MP4 only**: hybrid-fragmented MP4 where supported, fragmented MP4 fallback. MKV has been removed.
- **Uniform audio policy**: one setting for every track — 128 kb/s target (Opus VBR), 48 kHz stereo. First track is the playback mix; the microphone is always on as a separate track. Game mode switches from mic + all PC audio to mic + Discord + game.
- **Installer and portable editions**: lowercase `bloop-setup.exe` and `bloop.exe` in `%USERPROFILE%\Desktop\bloop\`. Unset hotkey buttons (`Screenshot (unset)`, `Record (unset)`, `Clip (unset)`) enter shortcut-capture mode on first click instead of firing the action. Per-user install, Desktop and Start Menu shortcuts, autostart migration, and uninstall that preserves user data and the runtime cache. Both editions share settings and runtime under `%LOCALAPPDATA%\Bloop\Blood-v1`.
- **Offline runtime self-repair**: bundled FFmpeg `n9.1-70-g8012bd6348` LGPL shared DLLs are SHA-256 verified at startup and repaired if missing or damaged.

## Install and usage

1. Quit any running Bloop instance from the tray (single-instance mutex `BloopSingleInstance` blocks install/update while running).
2. Choose one:
   - **Installer**: run `%USERPROFILE%\Desktop\bloop\bloop-setup.exe`. Installs per user to `%LOCALAPPDATA%\Programs\Bloop`, creates Desktop and Start Menu shortcuts. Uninstall removes only the installed copy's `HKCU\...\Run\Bloop` autostart command; settings, recordings, and the runtime cache survive.
   - **Portable**: run `%USERPROFILE%\Desktop\bloop\bloop.exe` directly. On first launch it provisions the verified FFmpeg runtime into `%LOCALAPPDATA%\Bloop\Blood-v1\runtime`.
3. Complete first-run setup (save folder, hotkeys, theme, audio mode). Replay starts automatically when capture is ready; closing the window keeps replay running.
4. Use tray buttons or the configured hotkeys for Screenshot, Record (toggle), and Clip (save replay). Advanced settings expose resolution (Native/720p/1080p/1440p), FPS (30/60), bitrate (0 = auto), encoder preset, hotkeys, game mode, autostart, and theme.
5. If media files are reported missing, use **Repair media files** in the UI or restart Bloop; the embedded pinned runtime is re-provisioned with SHA-256 verification.

Settings file: `bloop-settings.json` in the shared data directory (legacy `settings.json` is migrated on save). Runtime: `%LOCALAPPDATA%\Bloop\Blood-v1\runtime`.

## Encoding policy

### Video

| Item | Policy |
| --- | --- |
| Adapter selection | Enumerate physical DXGI adapters, exclude software, rank capability; prefer the capture vendor within each codec tier |
| Codec order | AV1 -> HEVC -> H.264 |
| Encoders | AMD AMF, NVIDIA NVENC, Intel QSV, bound to a specific adapter index |
| Auto bitrate | `8 Mbps x (width x height x fps) / (1920 x 1080 x 30)`, scaled by codec efficiency: AV1 60%, HEVC 80%, H.264 100%; clamped to 1-60 Mbps |
| Manual bitrate | Non-zero Mbps value in Advanced settings overrides auto |
| Resolution / FPS | Native, 720p, 1080p, 1440p (aspect-preserving); 30 or 60 fps |
| Tuning | RDNA4 preset and VBR tuning on the matched adapter with Auto preset, auto bitrate, and `pixels x fps <= 297,216,000` |
| Container | Hybrid-fragmented MP4; fragmented MP4 fallback (`frag_keyframe+empty_moov+default_base_moof+delay_moov`). No MKV |
| CPU fallback | None — no software video encoder fallback |

### Audio

| Item | Policy |
| --- | --- |
| Uniform setting (all tracks) | 128 kb/s target, 48 kHz stereo |
| Codec preference | `libopus` (VBR) -> AAC -> MP3 -> PCM_F32LE, gated by MP4 muxer support |
| Track 1 | Playback mix |
| Microphone | Always on, separate track; separate tracks increase file size |
| Game mode | Off: mic + all PC audio. On: mic + Discord + game |

## Published v0.1.0 artifacts (measured)

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| `bloop.exe` (portable) | 128105984 | `7fedcaf54b81e5138e747a19ee17855ef310b3a0dd9f7754ffac8ca465881796` |
| `bloop-setup.exe` (installer) | 49534733 | `d3673d83b61a009d929f68a061c9bc95462e9708fc0f12db8e42acde9b5cbb0b` |

Both files are on the Desktop and match the values verified in the final test pass.

## Verification status

**Verified in this build**
- Shortcut capture works with the versioned window title; unset main buttons enter shortcut-capture mode instead of firing an action. Pending actions use a bitmask and global hotkeys poll independently of tray actions. Video encoder flush on stop plus destination-timebase mux timestamp validation keep video frame count and duration intact (125 frames / 4.17 s in a 4 s record proof).
- Blood `0.0.30` toolchain, FFmpeg `n9.1-70-g8012bd6348` (pinned LGPL shared runtime), Inno Setup `7.1.1`.
- 22/22 unit tests passing.
- Staged build and runtime validation: GUI subsystem, embedded icon, clean extraction, and SHA-256 repair of missing/corrupt runtime DLLs; installer payload uses that validated portable executable.
- Explicit AMF binding probe; harness ground-truth, probe, record, game, and replay checks passing.

**Implemented but not hardware-validated**
- NVIDIA NVENC, Intel QSV, and APU encoding paths are implemented but need real hardware testing. All verified encoding evidence comes from the AMD AMF development host; no claims are made for other vendors. Hybrid-laptop vendor preference follows the DXGI capture adapter.

## Known limitations

- Opus VBR targeting 128 kb/s typically measures ~85-135 kb/s depending on signal.
- The first Mix audio track ends roughly 90-145 ms before the video track (tail silence).
- A benign `[libopus] 1 frames left in queue` stderr warning can appear on buffering shutdown.
- Short 2.2 s game-mode proof files may lack a `moof` atom; they decode cleanly.
- No CPU software video encoder fallback: recording requires a supported hardware encoder.
- On hybrid laptops, encoder vendor preference follows the DXGI capture adapter rather than a user-selected GPU.
- Multiple audio tracks increase output file size.

## Build and verify

From the repository root in PowerShell, with Windows x64, Blood `0.0.30`, Python 3, LLVM with the Windows SDK, Inno Setup 7.1.1, and pinned FFmpeg headers/import libraries/runtime kept together (see `PUBLISH.md`):

```powershell
blood test
python -B build-portable.py
& "${env:ProgramFiles}\Inno Setup 7\ISCC.exe" "/DPayload=$HOME/Desktop/bloop/bloop.exe" "/O$HOME/Desktop/bloop" bloop.iss
```

Both editions land in `%USERPROFILE%\Desktop\bloop\`. Stop on any failure. `build-portable.py` checks the icon, GUI subsystem, clean extraction, and damaged runtime repair before replacing the Desktop copy; set `BLOOP_BUILD_TEMP` to override the scratch location.

## License and redistribution

- FFmpeg shared DLLs (`avcodec-63`, `avformat-63`, `avutil-61`, `swscale-10`, `swresample-7`) are LGPL v3 or later; `runtime/LICENSE.txt` is the LGPLv3 text at FFmpeg commit `8012bd6348`.
- The GPLv3 text (§4(b)) is in [GPLv3.txt](../GPLv3.txt); prominent FFmpeg attribution, the exact configure line for pinned build `n9.1-70-g8012bd6348`, a three-year written source offer, and relinking guidance are in [FFmpeg-NOTICE.md](../FFmpeg-NOTICE.md) and the v0.1.0 GitHub release description (see https://ffmpeg.org/legal.html). Runtime self-repair restores the pinned DLL set; relinked installations require rebuilding from Bloop source with replacement digests. The published v0.1.0 binaries embedded the four notices listed below; published `v0.1.1` adds `GPLv3.txt` and `FFmpeg-NOTICE.md`.
- Bloop itself is MIT licensed, Copyright (c) 2026 nathwn12 ([LICENSE](../LICENSE)); the bundled FFmpeg libraries remain under their own LGPL v3+ terms.
- Distributed notices in v0.1.0 (four): `LICENSE` (Bloop MIT), `BLOOD-LICENSE.txt` (Blood MIT, © 2026 Anomaly), `assets/fonts/Cinzel-OFL.txt` (Cinzel, SIL OFL 1.1), and `runtime/LICENSE.txt` (FFmpeg LGPLv3 at commit `8012bd6348`). The portable edition extracted these to `%LOCALAPPDATA%\Bloop\Blood-v1\licenses`; the installer placed them in `{app}\licenses`. Published v0.1.0 binaries contained these four notices; published v0.1.1 embeds all six including `GPLv3.txt` and `FFmpeg-NOTICE.md`.