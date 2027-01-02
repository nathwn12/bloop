# Bloop 0.1.2 release builds

Use Windows x64, Blood 0.0.30, Python 3, LLVM with the Windows SDK and Inno Setup 7.1.1. Keep the pinned FFmpeg headers, import libraries and runtime together. Run commands from the repository root. Quit any running Bloop from the tray before installing or replacing a Desktop/installed copy.

## Checks

```powershell
blood check
blood lint
blood test
python -B packaging/check_repo.py
node readme-kit/readme-kit.mjs lint .
```

Stop on any failure. `blood test` is stricter than the old `PUBLISH.md` gate and currently runs 27 tests. `packaging/check_repo.py` verifies version consistency, packaging sources, embedded notice sources, runtime manifest hashes and documentation links.

## Release candidate (does not touch Desktop or autostart)

```powershell
$out = "$HOME\bloop-v0.1.2"
python -B packaging/build-portable.py --out $out
& "${env:ProgramFiles}\Inno Setup 7\ISCC.exe" "/DPayload=$out\bloop.exe" "/O$out" packaging\bloop.iss
```

Both editions land in `$out` as `bloop.exe` and `bloop-setup.exe`. The portable builder checks the icon, GUI subsystem, fixed VERSIONINFO, clean embedded runtime extraction, byte-identical notices and missing/corrupt DLL repair before atomically writing the staged executable. It validates in an isolated temporary `LOCALAPPDATA` profile, so the build does not depend on or modify the live runtime cache.

## Desktop publish (requires Bloop closed)

```powershell
python -B packaging/build-portable.py
& "${env:ProgramFiles}\Inno Setup 7\ISCC.exe" "/DPayload=$HOME/Desktop/bloop/bloop.exe" "/O$HOME/Desktop/bloop" packaging\bloop.iss
```

Without `--out`, both editions land in `%USERPROFILE%\Desktop\bloop\` and the portable builder also migrates the current copy's legacy autostart value. Set `BLOOP_BUILD_TEMP` to override the build scratch location. The installer uses the same validated portable payload and installs per user. Both editions share settings, licenses and runtime under `%LOCALAPPDATA%\Bloop\Blood-v1`.

## Screenshots and measurements

- Headless fixture screenshots: `tools/shot.ps1 -Exe <candidate>\bloop.exe -Out docs` (writes `setup.png` and `screenshot.png` from Bloop's own offscreen fixture window).
- Final measured artifact names, byte sizes and SHA-256 hashes are recorded in `docs/RELEASE-NOTES.md` and `docs/RELEASE.md`. For an unpublished candidate, label them clearly as candidate artifacts and record a fresh measurement after the deliberate rebuild.

## Single source of truth

Version lives only in `package.blood`. `packaging/build-portable.py` verifies it against `packaging/bloop.iss` and `main.blood` and regenerates `native/version.h` before compiling native code; `readme-kit/config.json` reads it for the README hero. `blood pkg update` checks the locked dependency set (currently Blood `v0.0.30`, `c28f0905`).

FFmpeg LGPL/GPL notices and the exact source/configure offer are in `GPLv3.txt`, `FFmpeg-NOTICE.md`, `README.md` and `docs/RELEASE.md`; both editions embed all six notices and `packaging/build-portable.py` validates the portable notice set.
