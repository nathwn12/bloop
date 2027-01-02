# Bloop release checklist

## v0.1.1 release (published 2027-01-02)

Status: published as tag/release `v0.1.1` at https://github.com/nathwn12/bloop/releases/tag/v0.1.1. `main` was pushed through release commit `85acf59`; the published assets match the measured digests below. The Desktop copies were refreshed to the published v0.1.1 assets on 2027-01-02 and verified against the same digests.

### Local gate (v0.1.1)

- [x] Version bumped to `0.1.1` in `package.blood`, `bloop.iss`, `main.blood`, `build-portable.py`, `native/version.h`, README badge/pill, `PUBLISH.md`, `AGENTS.md` and `FFmpeg-NOTICE.md`; `build-portable.py` regenerates `native/version.h` before compiling so native chrome/About strings match.
- [x] `blood check` clean, `blood lint` advice-only (exit 0), `blood test` 22/22 passed, `node readme-kit/readme-kit.mjs lint .` PASS on Blood 0.0.30.
- [x] Portable build validated: GUI subsystem, icon, VERSIONINFO `0.1.1.0`, runtime provisioning/self-repair, and all six notices extracted byte-identical (resources 208-213).
- [x] Installer compiled with Inno Setup 7.1.1 from the validated portable payload; all six notice files included in `{app}\licenses`.
- [x] Release notes updated with v0.1.1 measurements; published v0.1.0 facts preserved below.
- [x] Headless fixture screenshots regenerated with `tools/shot.ps1` from the v0.1.1 build (`docs/setup.png`, `docs/screenshot.png`), both visibly showing `v0.1.1`.
- [x] Attribution and license hygiene: six notices embedded/distributed in both editions (`LICENSE`, `BLOOD-LICENSE.txt`, `Cinzel-OFL.txt`, `FFmpeg-LGPLv3.txt`, `GPLv3.txt`, `FFmpeg-NOTICE.md`); no private paths or secrets in tracked files.
- [x] Final owner verification and publication: `main` pushed through `85acf59`, tag `v0.1.1` created, GitHub Release published at https://github.com/nathwn12/bloop/releases/tag/v0.1.1 with both assets matching the measured digests and the compliance links in the release description.
- [x] Desktop artifact refresh: downloaded the published `bloop.exe` and `bloop-setup.exe` release assets, verified SHA-256, and copied them to `%USERPROFILE%\Desktop\bloop\` on 2027-01-02 while the installed copy remained running; Desktop hashes match the published v0.1.1 assets.
- [ ] Hardware-validate NVIDIA NVENC, Intel QSV and APU encoding paths on target machines; current verified encoding evidence is AMD AMF only.

### Published artifacts (measured 2027-01-02)

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| `bloop.exe` | 128145408 | `83eefd5cd63732aa295f47e1a6975d4389224b433445328473e5413c69a4bea3` |
| `bloop-setup.exe` | 49560913 | `32755baf580a32ef5ba2be8b17febd197577ddeb1da7342115d3120e15244331` |

Published as the v0.1.1 release assets and copied to `%USERPROFILE%\Desktop\bloop\`; the temporary candidate scratch directory was removed after verification. Published `v0.1.0` artifacts below are historical and unchanged.

## v0.1.0 release checklist (published 2027-01-01 — historical)

Historical evidence for the published `v0.1.0` release; current v0.1.1 status is above. GitHub repo `https://github.com/nathwn12/bloop` is public and `main` is pushed. Tag and GitHub Release `v0.1.0` are published at https://github.com/nathwn12/bloop/releases/tag/v0.1.0; both assets match the measured digests below.

## Local gate

- [x] All unit tests passing (`blood test`: 22/22) and `blood check` clean on Blood 0.0.30.
- [x] Portable build validated: GUI subsystem, embedded icon, Windows VERSIONINFO, Cinzel-Bold font + license resources, hash-verified offline runtime, runtime self-repair (missing and corrupt DLL).
- [x] Installer build validated: lowercase `bloop-setup.exe`, Desktop + Start Menu shortcuts, publisher metadata, license files, clean overwrite of an existing install, settings and runtime cache preserved, uninstall removes only its own shortcuts/autostart entry.
- [x] Headless fixture screenshots regenerated with `tools/shot.ps1` (`docs/setup.png`, `docs/screenshot.png`), no personal paths or visible window.
- [x] Real-exe UX checks: version pill opens the About panel (HTCAPTION excludes pill), unset button click enters shortcut capture with versioned window title (`Bloop 0.1.0`), Esc cancels, mux P0 fixed (125/125 video frames in 4 s record proof), full harness suite PASS.
- [x] Visual check of the native chrome (WS_CAPTION removed): single integrated 36 px brand row (icon, Cinzel wordmark, `v0.1.0` pill, custom caption buttons), compact non-stretched buttons, 440x620 initial size, window title `Bloop 0.1.0`.
- [x] Visual check of the simple dark About dialog (Bloop / nathwn12 / MIT / Blood / Cinzel / FFmpeg credits) against the main window.
- [x] Full harness suite passing against the published portable (ground truth, probe, record, game record, replay, clean decode).
- [x] Attribution and license hygiene: MIT `LICENSE`, `BLOOD-LICENSE.txt`, `assets/fonts/Cinzel-OFL.txt`, FFmpeg LGPLv3 `runtime/LICENSE.txt`, no private paths or secrets in tracked files; all four v0.1.0 notices distributed with both editions (v0.1.1 adds `GPLv3.txt` and `FFmpeg-NOTICE.md`; see v0.1.1 section above).
- [x] Single version source of truth in `package.blood` verified by `build-portable.py` against `main.blood`, `bloop.iss` and generated `native/version.h`.
- [x] `RELEASE-NOTES.md` records the exact measured SHA-256 and byte sizes of the published artifacts.


## Final local artifacts (measured)

Both files are in `%USERPROFILE%\Desktop\bloop\` and match `RELEASE-NOTES.md`:

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| `bloop.exe` | 128105984 | `7fedcaf54b81e5138e747a19ee17855ef310b3a0dd9f7754ffac8ca465881796` |
| `bloop-setup.exe` | 49534733 | `d3673d83b61a009d929f68a061c9bc95462e9708fc0f12db8e42acde9b5cbb0b` |

## Post-publication decisions and open items

- [x] GitHub repository created, `main` pushed, and visibility set to public (owner approved).
- [x] Tag `v0.1.0` and GitHub Release created (published at https://github.com/nathwn12/bloop/releases/tag/v0.1.0).
- [x] Tracked large binaries decision: keep `runtime/*.dll` (~125.8 MB, including 96.3 MB `avcodec-63.dll`) and 156 `vendor/ffmpeg` files committed in public history for reproducible offline builds; clone size accepted.
- [x] FFmpeg LGPL v3+ compliance package in repo and v0.1.0 release description: [GPLv3.txt](GPLv3.txt) (§4(b)), [FFmpeg-NOTICE.md](FFmpeg-NOTICE.md) (prominent attribution, exact configure line for `n9.1-70-g8012bd6348`, three-year written source offer, relinking guidance).
- [x] Next rebuild embedding complete in source and verified in a local temp build on 2027-01-02: [GPLv3.txt](GPLv3.txt) and [FFmpeg-NOTICE.md](FFmpeg-NOTICE.md) are embedded as runtime resources 212/213 and provisioned by portable first-run alongside the original four notices; the installer includes all six in `{app}\licenses`. Published v0.1.0 assets remain unchanged and still ship the original four notices; published v0.1.1 supplies all six.
- [x] Note the unsigned-executable SmartScreen warning on first run (code signing is not configured); documented in README.md and RELEASE-NOTES.md.
- [ ] Hardware-validate NVIDIA NVENC, Intel QSV and APU encoding paths on target machines; current verified encoding evidence is AMD AMF only.
- [x] Owner-approved `v0.1.0` GitHub Release published 2027-01-01; live local testing on additional hardware remains open (see hardware-validate item).
- [ ] Deliberate design note: Bloop uses its own dark native chrome even when the app theme is set to Light (same Blood palette as Bleep, distinct simple layout with no menubar); Win10 gets a dark DWM frame via `DwmExtendFrameIntoClientArea`, Win11 gets rounded corners/Mica.
