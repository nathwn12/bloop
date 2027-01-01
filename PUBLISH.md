# Bloop 0.1.0 release builds

Use Windows x64, Blood 0.0.30, Python 3, LLVM with the Windows SDK and Inno Setup 7.1.1. Keep the pinned FFmpeg headers, import libraries and runtime together.

Quit Bloop from the tray first. From the repository root in PowerShell run

    blood test
    python -B build-portable.py
    & "${env:ProgramFiles}\Inno Setup 7\ISCC.exe" "/DPayload=$HOME/Desktop/bloop/bloop.exe" "/O$HOME/Desktop/bloop" bloop.iss

Both editions land in `%USERPROFILE%\Desktop\bloop\`. Stop on any failure. The portable builder checks the icon, GUI subsystem, clean extraction and damaged runtime repair before replacing the Desktop copy. Set BLOOP_BUILD_TEMP to override the build scratch location. The installer uses the same portable payload and installs per user. Both editions share settings and runtime under %LOCALAPPDATA%\Bloop\Blood-v1.

Final measured artifact names, sizes and SHA-256 hashes are recorded in `RELEASE-NOTES.md` and `RELEASE.md`.

Version is a single source of truth in `package.blood`; `build-portable.py` verifies it against `bloop.iss`, `main.blood`, and generates `native/version.h` used by the native C chrome and About panel. The prior working version is banked at local-only tag `baseline-89074a5` (not pushed). FFmpeg LGPL/GPL notices and the exact source/configure offer are in `GPLv3.txt`, `FFmpeg-NOTICE.md`, `README.md` and `RELEASE.md`; current source embeds all six notices in both editions and `build-portable.py` validates the portable notice set.
