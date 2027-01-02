# AGENTS.md — Bloop

Bloop is a Windows x64 screen recorder (Windows 10 22H2+ / 11) with continuous replay, manual recording, and screenshots, written in Blood 0.0.30 plus native C and FFmpeg. Version 0.1.2 is prepared as a local, **unpublished** release candidate. The latest published release remains `v0.1.1` at `https://github.com/nathwn12/bloop/releases/tag/v0.1.1` (2027-01-02); `v0.1.0` is the prior published release at `https://github.com/nathwn12/bloop/releases/tag/v0.1.0` (2027-01-01).

## Layout

- Root: `main.blood`, `package.blood`, `package.lock`, `blood-lint.json`, `AGENTS.md`, `README.md`, license/notice files, `assets/`, `native/`, `runtime/`, `src/`, `vendor/`.
- `packaging/`: `build-portable.py` (portable build/validation/staging), `bloop.iss` (Inno Setup installer), `check_repo.py` (version/notices/manifest/link gate).
- `docs/`: `PUBLISH.md`, `RELEASE.md`, `RELEASE-NOTES.md`, `setup.png`, `screenshot.png`.
- `skills/bloop/SKILL.md`: repo-local agent workflow skill; keep it aligned with this file and the docs.
- `readme-kit/`, `.github/workflows/ci.yml`, `tools/shot.ps1`: README hero/lint gate, CI, headless fixture screenshots.

## Single source of truth

- `package.blood` owns version (`0.1.2`) and toolchain (`0.0.30`). `packaging/build-portable.py` verifies it against `packaging/bloop.iss` and `main.blood`, and regenerates `native/version.h` before compiling the native chrome and About panel. The build script carries no app version literal; `native/version.h` is generated.
- `readme-kit/config.json` reads version from `package.blood`. Never hand-edit the hero between `<!-- readme-kit:begin hero -->` and `<!-- readme-kit:end hero -->`; regenerate with `node readme-kit/readme-kit.mjs sync .` then `node readme-kit/readme-kit.mjs lint .`.
- Installer and portable builds land in `%USERPROFILE%\Desktop\bloop\` as lowercase `bloop.exe` and `bloop-setup.exe`. For an unpublished candidate, stage with `python -B packaging/build-portable.py --out DIR` and ISCC `/DPayload=DIR\bloop.exe /O DIR packaging\bloop.iss`; `--out` does not touch the Desktop, autostart or live instance. The installed per-user copy lives under `%LOCALAPPDATA%\Programs\Bloop`; settings, runtime and licenses live under `%LOCALAPPDATA%\Bloop\Blood-v1`.
- Measured release/candidate artifact names, byte sizes and SHA-256 hashes live in `docs/RELEASE-NOTES.md` and `docs/RELEASE.md`. Update only after a deliberate rebuild and fresh measurement; keep unpublished candidate evidence clearly labeled until the owner pushes, tags and publishes.

## Build and verification

- Quit any running Bloop from the tray first for Desktop/installed replacement; `BloopSingleInstance` blocks publish/install while running. Candidate staging with `--out` does not require closing it.
- Toolchain: Blood 0.0.30, Python 3, LLVM with the Windows SDK, Inno Setup 7.1.1, pinned FFmpeg headers/import libraries/runtime. `blood pkg update` checks the locked dependency set (Blood `v0.0.30`, `c28f0905`); `package.lock` tracks Blood deps, not the app version.
- From repo root run `blood check`, `blood lint`, `blood test` (stricter than `PUBLISH.md`/README gate), `python -B packaging/check_repo.py`, `node readme-kit/readme-kit.mjs lint .`, `python -B packaging/build-portable.py`, and the `ISCC.exe` command in `docs/PUBLISH.md`. Stop on any failure. Set `BLOOP_BUILD_TEMP` to override the build scratch location.
- `packaging/build-portable.py` validates GUI subsystem, icon, fixed VERSIONINFO, clean embedded runtime extraction, byte-identical notices and missing/corrupt DLL repair in an isolated temporary `LOCALAPPDATA` profile before publishing. `--probe` exercises the same runtime/notice checks and prints `verify_ok=true all 6 files sha256 verified`.
- Headless fixture screenshots use `tools/shot.ps1 -Exe <candidate>\bloop.exe -Out docs`; it captures only Bloop's own offscreen fixture window, never the surrounding desktop. Keep personal paths and windows out of captures.

## Runtime and encoding

- Bundled FFmpeg `n9.1-70-g8012bd6348` LGPL shared DLLs and `LICENSE.txt` are embedded as resources 201–206 with `.provisioned` (207) and the six notices (208–213). Each normal launch extracts/verifies the embedded files byte-for-byte into `%LOCALAPPDATA%\Bloop\Blood-v1\runtime` and repairs missing, corrupt or redirected files offline. Keep `runtime/`, `vendor/ffmpeg/` headers, and import libraries together for offline reproducible builds.
- Hardware encoding enumerates physical DXGI adapters (software/remote adapters excluded) and binds AV1 → HEVC → H264 across AMD AMF, NVIDIA NVENC and Intel QSV. Verified encoding evidence is AMD AMF only; NVIDIA NVENC, Intel QSV, APU and hybrid-laptop binding paths remain unvalidated.
- MP4 only: hybrid-fragmented MP4 where supported, fragmented MP4 fallback. Uniform audio policy: 128 kb/s Opus VBR target, 48 kHz stereo, with libopus → AAC → MP3 → PCM fallback; microphone always a separate track. Game mode adds Discord and game process tracks.
- Unsigned SmartScreen warning is expected; code signing is not configured.
- Installer uninstall preserves recordings, settings, and runtime caches unless explicitly changed with owner approval.

## Editing discipline and safety

- Diagnose read-only first; use BOM-proof atomic tools (such as blood-forge) for file edits when appropriate, preserve newline style, and remove any `.pre-edit.bak` residue afterward.
- Do not kill or restart a running Bloop tray process during a user recording session without asking. Do not overwrite Desktop/installed copies or live runtime caches while preparing a candidate; stage under an artifacts/scratch directory with `--out`.
- Never commit, push, tag, publish a release or change release status without explicit owner approval.
- FFmpeg LGPLv3 compliance package is in `GPLv3.txt` and `FFmpeg-NOTICE.md`; current source and published v0.1.1 binaries (installer and portable) embed all six notices (resources 208–213, validated by `packaging/build-portable.py`). Published `v0.1.0` release assets shipped the original four notices. The hardware-validator item in `docs/RELEASE.md` remains open; do not mark it complete without evidence.
- Never claim NVIDIA/Intel/APU encoder verification, never claim no release exists when `v0.1.1`/`v0.1.0` are published, and never refer to the retired `BLEEK` brand.
- Report exact commands, hashes, verification results, and remaining gaps. Never claim tests passed unless you ran them.
