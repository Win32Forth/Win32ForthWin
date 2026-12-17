; Win32ForthWin per-user installer. One build for ARM64, one for x64.
; iscc /DArch=arm64 Install\Win32ForthWin.iss
; iscc /DArch=x64 Install\Win32ForthWin.iss
; Install\build-installers.bat stages a local payload and passes /DPayload.

#ifndef Arch
  #define Arch "arm64"
#endif

#ifndef Payload
  #define Payload "payload"
#endif

#define AppVersion "0.7.0"

#if Arch == "x64"
  #define AppArch "x64"
  #define ArchTag "x64"
  #define ArchAllowed "x64compatible"
  #define ExeName "w32fwin-x64.exe"
  #define ImageName "tkernel-x64.img"
  #define AppGuid "{{3B91D6E8-5A27-4C0F-9E14-8F6D2C7A1B53}"
#else
  #define AppArch "ARM64"
  #define ArchTag "arm64"
  #define ArchAllowed "arm64"
  #define ExeName "w32fwin.exe"
  #define ImageName "tkernel.img"
  #define AppGuid "{{7E2A9C14-6B0F-4E3A-8D55-1C4F8A2B6E90}"
#endif

[Setup]
AppId={#AppGuid}
AppName=Win32Forth {#AppArch}
AppVersion={#AppVersion}
AppVerName=Win32Forth {#AppVersion} {#AppArch}
AppPublisher=Win32Forth
AppComments=Win32Forth {#AppVersion} {#AppArch} console.
DefaultDirName={localappdata}\Programs\Win32Forth-{#AppArch}
DefaultGroupName=Win32Forth
DisableProgramGroupPage=yes
OutputDir=..\dist
OutputBaseFilename=Win32ForthWin-{#AppVersion}-{#ArchTag}
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed={#ArchAllowed}
ArchitecturesInstallIn64BitMode={#ArchAllowed}
PrivilegesRequired=lowest
UninstallDisplayName=Win32Forth {#AppVersion} {#AppArch}
WizardStyle=modern
CloseApplications=yes
RestartApplications=no

[Files]
Source: "{#Payload}\{#ArchTag}\{#ExeName}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Payload}\{#ArchTag}\build\{#ImageName}"; DestDir: "{app}\build"; Flags: ignoreversion
Source: "{#Payload}\{#ArchTag}\Win32ForthZ\Resources\*"; DestDir: "{app}\Win32ForthZ\Resources"; Flags: recursesubdirs ignoreversion

[Tasks]
Name: desktopicon; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Icons]
Name: "{autoprograms}\Win32Forth {#AppArch}"; Filename: "{app}\{#ExeName}"; WorkingDir: "{app}"
Name: "{autodesktop}\Win32Forth {#AppArch}"; Filename: "{app}\{#ExeName}"; WorkingDir: "{app}"; Tasks: desktopicon

[Messages]
FinishedLabel=Win32Forth {#AppArch} is installed. The shortcut starts in the install folder so COLD can find the kernel image and the library. Uninstall removes that folder.
