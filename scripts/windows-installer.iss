; Windows installer for SimpleDigi (Inno Setup 6). Built by CI after
; scripts/make-windows.sh: iscc /DAppVersion=<ver> /DSourceDir=<folder> this file.
; Output: artifacts/SimpleDigi-<ver>-win-x64-setup.exe
;
; Installs for the current user only (no administrator password) in
; %LOCALAPPDATA%\Programs\SimpleDigi, with a Start menu entry, an optional
; desktop icon and an uninstaller. Settings live in %APPDATA%\SimpleDigi,
; outside the program folder, so upgrades keep them and uninstalling leaves them.
; Not code-signed: SmartScreen still warns the first time.
; The pipeline is SimpleHPSDR's.

#ifndef AppVersion
  #error AppVersion must be defined (/DAppVersion=...)
#endif
#ifndef SourceDir
  #error SourceDir must be defined (/DSourceDir=...)
#endif

[Setup]
; The AppId identifies SimpleDigi to Windows across versions: never change it.
AppId={{7A1E3C52-64B9-4D0F-9C1B-52D6A0E8F3B7}
AppName=SimpleDigi
AppVersion={#AppVersion}
AppVerName=SimpleDigi {#AppVersion}
AppPublisher=KC2RGW
AppPublisherURL=https://github.com/kingsqueak/SimpleDigi
AppSupportURL=https://github.com/kingsqueak/SimpleDigi/issues
AppUpdatesURL=https://github.com/kingsqueak/SimpleDigi/releases
DefaultDirName={localappdata}\Programs\SimpleDigi
DefaultGroupName=SimpleDigi
DisableProgramGroupPage=yes
DisableDirPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
SetupIconFile=..\ui\src\SimpleDigi\Assets\icon.ico
UninstallDisplayIcon={app}\SimpleDigi.exe
UninstallDisplayName=SimpleDigi
OutputDir=..\artifacts
OutputBaseFilename=SimpleDigi-{#AppVersion}-win-x64-setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
; Close a running SimpleDigi (and its engine) before replacing files.
CloseApplications=force
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[InstallDelete]
; An upgrade starts from a clean program folder, so no file from an older
; version is left behind. Settings aren't in here.
Type: filesandordirs; Name: "{app}\*"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\SimpleDigi"; Filename: "{app}\SimpleDigi.exe"; WorkingDir: "{app}"
Name: "{autodesktop}\SimpleDigi"; Filename: "{app}\SimpleDigi.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\SimpleDigi.exe"; Description: "{cm:LaunchProgram,SimpleDigi}"; WorkingDir: "{app}"; Flags: nowait postinstall skipifsilent

[UninstallRun]
; Stop SimpleDigi and the engine it started, so a radio is never left with
; an engine and no window. First its window is closed, as the operator would:
; the program locks transmit and asks the engine to quit, and the engine
; unkeys the radio before it goes. Only what is still running after that is
; ended by force (taskkill /F gives the engine no chance to unkey; an engine
; with no program connected cannot stay keyed longer than the 10 seconds it
; waits for its holder). The engine on its own is stopped too.
Filename: "{sys}\WindowsPowerShell\v1.0\powershell.exe"; Parameters: "-NoProfile -NonInteractive -ExecutionPolicy Bypass -Command ""$p = Get-Process SimpleDigi -ErrorAction SilentlyContinue; $p | ForEach-Object -MemberName CloseMainWindow | Out-Null; $p | Wait-Process -Timeout 15 -ErrorAction SilentlyContinue; Get-Process SimpleDigi -ErrorAction SilentlyContinue | Stop-Process -Force; Get-Process simpledigi-engine -ErrorAction SilentlyContinue | Wait-Process -Timeout 5 -ErrorAction SilentlyContinue; Get-Process simpledigi-engine -ErrorAction SilentlyContinue | Stop-Process -Force"""; Flags: runhidden waituntilterminated; RunOnceId: "StopApp"
