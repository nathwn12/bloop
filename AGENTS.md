# AGENTS.md — Bloop

Bloop is a Windows x64 screen recorder (Windows 10 22H2+ / 11) with continuous replay, manual recording, and screenshots, written in Blood 0.0.30 plus native C and FFmpeg. Version 0.1.1 is the current local release candidate (not tagged or published yet); `v0.1.0` remains the published tag/release at `https://github.com/nathwn12/bloop/releases/tag/v0.1.0`.

## Single source of truth

- `package.blood` owns version (`0.1.1`) and toolchain (`0.0.30`). `build-portable.py` verifies it against `bloop.iss` and `main.blood`, and generates `native/version.h` used by the native chrome and About panel.
- `readme-kit/config.json` reads version from `package.blood`. Never hand-edit the hero between `<!-- readme-kit:begin hero -->` and `<!-- readme-kit:end hero -->`; regenerate with `node readme-kit/readme-kit.mjs sync .` then `node readme-kit/readme-kit.mjs lint .`.
- Installer and portable builds land in `%USERPROFILE%\Desktop\bloop\` as lowercase `bloop.exe` and `bloop-setup.exe`. The installed per-user copy lives under `%LOCALAPPDATA%\Programs\Bloop`.

## Build and verification

- Quit any running Bloop from the tray first; `BloopSingleInstance` blocks install while running.
- Toolchain: Blood 0.0.30, Python 3, LLVM with the Windows SDK, Inno Setup 7.1.1, pinned FFmpeg headers/import libraries/runtime.
- From repo root run `blood check`, `blood lint`, `blood test` (stricter than the `PUBLISH.md` / README `blood test` gate), `python -B build-portable.py`, the `ISCC.exe` command in `PUBLISH.md`, and `node readme-kit/readme-kit.mjs lint .`. Stop on any failure. Set `BLOOP_BUILD_TEMP` to override the build scratch location.
- Headless fixture screenshots use `tools/shot.ps1`; keep personal paths and windows out of captures.
- Final measured names, sizes and SHA-256 digests live in `RELEASE-NOTES.md` and `RELEASE.md`, matching the published release assets. Update only after a deliberate rebuild and fresh measurement.

## Runtime and encoding

- Bundled FFmpeg `n9.1-70-g8012bd6348` LGPL shared DLLs are SHA-256 verified at startup and self-repaired if missing or damaged. Keep `runtime/`, `vendor/ffmpeg/` headers, and import libraries together for offline reproducible builds.
- Hardware encoding enumerates physical DXGI adapters (software adapters excluded) and binds AV1 → HEVC → H264. Verified encoding evidence is AMD AMF only; NVIDIA NVENC, Intel QSV and APU paths remain unvalidated.
- MP4 only: hybrid-fragmented MP4 where supported, fragmented MP4 fallback. Uniform audio policy: 128 kb/s Opus VBR target, 48 kHz stereo, with libopus → AAC → MP3 → PCM fallback; microphone always a separate track.
- Unsigned SmartScreen warning is expected; code signing is not configured.
- Installer uninstall preserves recordings, settings, and runtime caches unless explicitly changed with owner approval.

## Editing discipline and safety

- Diagnose read-only first; use BOM-proof atomic tools (such as blood-forge) for file edits when appropriate, and remove any `.pre-edit.bak` residue afterward.
- Do not kill or restart a running Bloop tray process during a user recording session without asking.
- FFmpeg LGPLv3 compliance package is in `GPLv3.txt` and `FFmpeg-NOTICE.md`; v0.1.1 source builds embed all six notices in both installer and portable editions (resources 212/213, validated by `build-portable.py`). Published `v0.1.0` release assets still ship the original four notices; do not claim v0.1.1 is published until its tag and release exist. The hardware-validator item in `RELEASE.md` remains open; do not mark it complete without evidence.
- Never claim NVIDIA/Intel/APU encoder verification, never claim no release exists when `v0.1.0` is published, and never refer to the retired `BLEEK` brand.
- Report exact commands, hashes, verification results, and remaining gaps. Never claim tests passed unless you ran them.
