---
name: bloop
description: Build, test, package or audit Bloop (nathwn12/bloop), the Windows x64 Blood screen recorder with continuous replay, manual recording and screenshots. Use for Bloop features, OBS-free capture/encoding policy, vendored FFmpeg runtime and notice checks, Blood 0.0.30 build fixes, installer/portable release candidates and repo consistency gates.
---

# Bloop

Bloop is a Windows x64 screen recorder and continuous replay app written in **Blood 0.0.30** with native C Win32/DXGI/WASAPI/FFmpeg code. Work in the Bloop repository root. Current source version is in `package.blood` (0.1.2 is prepared locally as an unpublished candidate; v0.1.1 is the latest published release).

## Read first

1. `AGENTS.md` — repository rules, release status, safety and known limits.
2. `README.md` — user-facing behavior, build commands, licenses.
3. `docs/RELEASE.md` and `docs/RELEASE-NOTES.md` — release checklist and measured evidence.

## Layout

| Path | Purpose |
| --- | --- |
| `main.blood`, `src/` | Blood UI/state machine, settings, capture/encode pipeline, provisioning, tests |
| `native/` | C FFI: DXGI capture, WASAPI audio, FFmpeg encode/mux, tray, provisioning, chrome, shots |
| `packaging/` | `build-portable.py`, `bloop.iss`, `check_repo.py` |
| `docs/` | Screenshots, `PUBLISH.md`, `RELEASE.md`, `RELEASE-NOTES.md` |
| `runtime/`, `vendor/ffmpeg/` | Pinned LGPL runtime DLLs/licenses and FFmpeg headers/import libs |
| `readme-kit/`, `.github/workflows/` | Canonical README hero/lint and CI |
| `skills/bloop/` | This skill |

Never refer to the retired `BLEEK` brand.

## Version and release truth

- `package.blood` owns the app version. `packaging/build-portable.py` checks it against `packaging/bloop.iss` and `main.blood`, then regenerates `native/version.h` before compiling. Do not leave a hard-coded app version in the build script.
- `README.md` hero is generated from `readme-kit/config.json` (which reads `package.blood`). Edit body text, then run `node readme-kit/readme-kit.mjs sync .` and `... lint .`.
- Both editions embed six notices: `LICENSE`, `BLOOD-LICENSE.txt`, `assets/fonts/Cinzel-OFL.txt`, `runtime/LICENSE.txt`, `GPLv3.txt`, `FFmpeg-NOTICE.md` (PE resources 208–213). Installer places them in `{app}\licenses`; portable extracts to `%LOCALAPPDATA%\Bloop\Blood-v1\licenses`. The portable runtime resources are 201–207 (five DLLs, `LICENSE.txt`, `.provisioned`).

## Checks (from repo root)

```powershell
blood check
blood lint
blood test
python -B packaging/check_repo.py
node readme-kit/readme-kit.mjs lint .
```

Run all of them after changes. `blood test` includes pure policy/migration/hotkey/UI-helper tests. Then build:

```powershell
$out = "$HOME\bloop-v0.1.2"   # candidate staging folder
python -B packaging/build-portable.py --out $out
& "${env:ProgramFiles}\Inno Setup 7\ISCC.exe" `
  "/DPayload=$out\bloop.exe" `
  "/O$out" `
  packaging\bloop.iss
```

Set `BLOOP_BUILD_TEMP` to a scratch folder to override the build temp directory. Without `--out`, `build-portable.py` publishes to `%USERPROFILE%\Desktop\bloop\bloop.exe` and migrates the current copy's autostart entry; it refuses if `BloopSingleInstance` is held. Prefer `--out` for candidates so Desktop/live installs stay untouched. `build-portable.py` validates GUI subsystem, icon, fixed VERSIONINFO, runtime extraction, notice bytes and missing/corrupt DLL repair via `--probe` in an isolated `LOCALAPPDATA` profile.

## Fixing bugs

- Diagnose first; keep changes traceable and tests close to the pure logic.
- Preserve CRLF/LF style of edited files where practical; remove `.pre-edit.bak` residue.
- Native code: Windows x64 only, C23/clang via Blood FFI. FFmpeg APIs are pinned in `vendor/ffmpeg/include`. Runtime DLLs are loaded from `%LOCALAPPDATA%\Bloop\Blood-v1\runtime` after `bloop_ff_init`.
- Blood ownership is strict: prefer cloning small `str`/`Vec` values when passing to read-borrow params if the compiler asks, and avoid changing service signatures without updating `src/*` externs and native definitions.
- Do not claim NVIDIA NVENC, Intel QSV or APU encoding verification; only AMD AMF has real hardware evidence. Do not add CPU video fallback claims.

## Docs and screenshots

- Headless fixture screenshots (no desktop capture): `tools/shot.ps1 -Exe <candidate>\bloop.exe -Out docs` (writes `setup.png` and `screenshot.png` at 440×620 from Bloop's own offscreen window). Version pill must match `package.blood`.
- Keep `docs/RELEASE-NOTES.md` and `docs/RELEASE.md` marked unpublished for a candidate; only record assets as published after owner-approved push/tag/release. Update measured byte sizes/SHA-256 only after a deliberate rebuild.
- Keep links valid relative to moved files; `packaging/check_repo.py` checks docs/skills/AGENTS links, version consistency, notices, `bloop.iss` sources and runtime manifest hashes.

## Non-negotiable safety

- Never commit, push, tag or publish unless explicitly asked by the owner.
- Quit Bloop from the tray before installing/updating/replacing installed binaries; never kill a running tray process during a recording without asking.
- Unsigned binaries trigger SmartScreen; code signing is not configured.
