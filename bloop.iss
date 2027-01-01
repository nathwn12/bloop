; Build with ISCC.exe /DPayload=C:\path\to\bloop.exe /Opath\to\output bloop.iss
; The verified portable executable includes the offline repair runtime.
#ifndef Payload
#error Supply /DPayload= with an absolute path to the verified portable executable.
#endif
[Setup]
AppId={{CC01F28C-E03E-438C-B72F-5DA84F181BB4}
AppName=Bloop
AppVersion=0.1.1
AppPublisher=nathwn12
AppPublisherURL=https://github.com/nathwn12
AppComments=Continuous replay, recording and screenshots for Windows
VersionInfoVersion=0.1.1.0
VersionInfoCompany=nathwn12
VersionInfoDescription=Bloop installer
VersionInfoCopyright=Copyright (C) 2026 nathwn12
DefaultDirName={localappdata}\Programs\Bloop
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
AppMutex=BloopSingleInstance
CloseApplications=no
RestartApplications=no
SetupIconFile=native\bloop.ico
UninstallDisplayIcon={app}\bloop.exe
OutputBaseFilename=bloop-setup
Compression=lzma2/fast
WizardStyle=modern

[Messages]
SetupAppRunningError=%1 is running. Finish recording and quit Bloop from the tray before continuing.%n%nClick OK to retry or Cancel to exit.
UninstallAppRunningError=%1 is running. Finish recording and quit Bloop from the tray before uninstalling.%n%nClick OK to retry or Cancel to exit.

[Files]
Source: "{#Payload}"; DestDir: "{app}"; DestName: "bloop.exe"; Flags: ignoreversion
Source: "LICENSE"; DestDir: "{app}\licenses"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "BLOOD-LICENSE.txt"; DestDir: "{app}\licenses"; Flags: ignoreversion
Source: "assets\fonts\Cinzel-OFL.txt"; DestDir: "{app}\licenses"; Flags: ignoreversion
Source: "runtime\LICENSE.txt"; DestDir: "{app}\licenses"; DestName: "FFmpeg-LGPLv3.txt"; Flags: ignoreversion
Source: "GPLv3.txt"; DestDir: "{app}\licenses"; Flags: ignoreversion
Source: "FFmpeg-NOTICE.md"; DestDir: "{app}\licenses"; Flags: ignoreversion

[Icons]
Name: "{userprograms}\Bloop"; Filename: "{app}\bloop.exe"; WorkingDir: "{app}"
Name: "{autodesktop}\Bloop"; Filename: "{app}\bloop.exe"; WorkingDir: "{app}"

[Code]
// Only remove startup commands owned by the installed copy. Portable copies
// and all user data, including the shared runtime cache, survive uninstall.
procedure CurUninstallStepChanged(Step: TUninstallStep);
var
  Command, QuotedExe, RunKey: String;
begin
  if Step <> usPostUninstall then Exit;
  RunKey := 'Software\Microsoft\Windows\CurrentVersion\Run';
  QuotedExe := '"' + ExpandConstant('{app}\bloop.exe') + '"';
  if RegQueryStringValue(HKCU, RunKey, 'Bloop', Command) and
     ((CompareText(Command, QuotedExe + ' --tray') = 0) or
      (CompareText(Command, QuotedExe) = 0)) then
    RegDeleteValue(HKCU, RunKey, 'Bloop');
end;