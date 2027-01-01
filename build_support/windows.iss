; The Windows installer. build_support/release.py compiles it.
; It offers everyone on the PC (Program Files, asks for an administrator) or only the
; current user (their AppData folder). Uninstalling keeps the downloaded models in %LOCALAPPDATA%\Malevolent Mucs.
[Setup]
AppId=org.malevolentmucs.app
AppName=Malevolent Mucs
AppVersion={#AppVersion}
AppPublisher=Malevolent Mucs
AppPublisherURL={#SourceUrl}
VersionInfoVersion={#NumericVersion}
DefaultDirName={autopf}\Malevolent Mucs
DisableProgramGroupPage=yes
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog commandline
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Older ones ignore the UTF-8 setting in cmake/windows/mucs.manifest. GitHub tests on Server 2022.
MinVersion=10.0.18362
UninstallDisplayIcon={app}\Malevolent Mucs.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Tasks]
Name: desktopicon; Description: "{cm:CreateDesktopIcon}"; Flags: unchecked

[Files]
Source: "{#Payload}\*"; DestDir: "{app}"; Flags: recursesubdirs ignoreversion

[Icons]
Name: "{autoprograms}\Malevolent Mucs"; Filename: "{app}\Malevolent Mucs.exe"
Name: "{autodesktop}\Malevolent Mucs"; Filename: "{app}\Malevolent Mucs.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Malevolent Mucs.exe"; Description: "{cm:LaunchProgram,Malevolent Mucs}"; Flags: nowait postinstall skipifsilent
