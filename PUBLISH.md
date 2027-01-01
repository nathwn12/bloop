# Bloop 0.1.0 test builds

Use Windows x64, Blood 0.0.25, Python 3, LLVM with the Windows SDK and Inno Setup 6. Keep the pinned FFmpeg headers, import libraries and runtime together.

Quit Bloop from the tray first. From the repository root in PowerShell run

    blood test
    python -B build-portable.py
    & "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe" "/DPayload=$HOME\Desktop\bloop.exe" "/O$HOME\Desktop" bloop.iss

Stop on any failure. The portable builder checks the icon, GUI subsystem, clean extraction and damaged runtime repair before replacing the Desktop copy. Set BLOOP_BUILD_TEMP to override the build scratch location. The installer uses the same portable payload and installs per user. Both editions share settings and runtime under %LOCALAPPDATA%\Bloop\Blood-v1.

This is a private test build. Review FFmpeg redistribution terms and source obligations before external publication.
