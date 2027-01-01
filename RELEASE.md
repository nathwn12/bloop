# Bloop 0.1.0 release checklist

Local publication prep is in final verification; **no GitHub repository, tag or release has been created or pushed**. Each item below requires explicit owner approval before external publication.

## Local gate

- [x] All unit tests passing (`blood test`: 22/22) and `blood check` clean on Blood 0.0.30.
- [x] Portable build validated: GUI subsystem, embedded icon, Windows VERSIONINFO, Cinzel-Bold font + license resources, hash-verified offline runtime, runtime self-repair (missing and corrupt DLL).
- [x] Installer build validated: lowercase `bloop-setup.exe`, Desktop + Start Menu shortcuts, publisher metadata, license files, clean overwrite of an existing install, settings and runtime cache preserved, uninstall removes only its own shortcuts/autostart entry.
- [x] Headless fixture screenshots regenerated with `tools/shot.ps1` (`docs/screenshot.png`, `docs/about.png`), no personal paths or visible window.
- [x] Real-exe UX checks: version pill opens the About panel (HTCAPTION excludes pill), unset button click enters shortcut capture with versioned window title (`Bloop 0.1.0`), Esc cancels, mux P0 fixed (125/125 video frames in 4 s record proof), full harness suite PASS.
- [x] Visual check of the native chrome (WS_CAPTION removed): single integrated 36 px brand row (icon, Cinzel wordmark, `v0.1.0` pill, custom caption buttons), compact non-stretched buttons, 440x620 initial size, window title `Bloop 0.1.0`.
- [x] Visual check of the simple dark About dialog (Bloop / nathwn12 / MIT / Blood / Cinzel / FFmpeg credits) against the main window.
- [x] Full harness suite passing against the published portable (ground truth, probe, record, game record, replay, clean decode).
- [x] Attribution and license hygiene: MIT `LICENSE`, `BLOOD-LICENSE.txt`, `assets/fonts/Cinzel-OFL.txt`, FFmpeg LGPLv3 `runtime/LICENSE.txt`, no private paths or secrets in tracked files; all four notices distributed with both editions.
- [x] Single version source of truth in `package.blood` verified by `build-portable.py` against `main.blood`, `bloop.iss` and generated `native/version.h`.
- [x] `RELEASE-NOTES.md` records the exact measured SHA-256 and byte sizes of the published candidates.

## Owner approval required before external publication

- [ ] Choose whether to create the GitHub repository and push the current branch. `bloop_open_home` and the About panel link to profile `github.com/nathwn12`; switch to `https://github.com/nathwn12/bloop` once the repo exists.
- [ ] Choose whether to create a local/git tag and which name to use (deferred to owner).
- [ ] Decide on tracked large binaries: `runtime/*.dll` (~125.8 MB, including 96.3 MB `avcodec-63.dll`) and 163 `vendor/ffmpeg` files are committed for reproducible offline builds. Options: keep as-is, move to Git LFS, or fetch pinned runtime at build time (weakens offline reproducibility).
- [ ] FFmpeg LGPL v3+ compliance review: add the GPLv3 text (§4(b)), prominent FFmpeg attribution, exact source/configure/third-party-library offer for pinned build `n9.1-70-g8012bd6348` to the public release description and distribution, and confirm runtime self-repair satisfies LGPLv3 relinking obligations.
- [ ] Note the unsigned-executable SmartScreen warning on first run (code signing is not configured).
- [ ] Hardware-validate NVIDIA NVENC, Intel QSV and APU encoding paths on target machines; current verified encoding evidence is AMD AMF only.
- [ ] Final owner sign-off on a GitHub Release after live local testing.
- [ ] Deliberate design note: Bloop uses its own dark native chrome even when the app theme is set to Light (same Blood palette as BLEEK, distinct simple layout with no menubar); Win10 gets a dark DWM frame via `DwmExtendFrameIntoClientArea`, Win11 gets rounded corners/Mica.
