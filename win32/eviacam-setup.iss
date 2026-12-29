; Inno Setup script for the community Windows build of Enable Viacam 2.1.4
; Build: ISCC.exe /O"C:\build\dist" eviacam-setup.iss

#define MyAppName "Enable Viacam (eviacam)"
#define MyAppVersion "2.1.4"
#define MyAppPublisher "Community build (based on Enable Viacam by Cesar Mauri Loba)"
#define MyAppExeName "eviacam.exe"
#define MyStageDir "C:\build\stage\eViacam"

[Setup]
AppId={{A7C3F0A2-5B8E-4D1C-9E6F-2D4B8C1A7E45}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion} (win64, 1080p60 cameras)
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\eViacam
DefaultGroupName=Enable Viacam
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=C:\build\dist
OutputBaseFilename=eViacam-2.1.4-win64-1080p60-Setup
SetupIconFile=C:\build\eviacam\win32\installer.ico
InfoAfterFile=C:\build\eviacam\win32\Info\InfoAfter.rtf
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ShowLanguageDialog=no
UninstallDisplayIcon={app}\{#MyAppExeName}
VersionInfoVersion=2.1.4.0
VersionInfoProductVersion=2.1.4
VersionInfoDescription=Enable Viacam 2.1.4 community Windows x64 build
CloseApplications=yes

[Languages]
Name: "chinesesimplified"; MessagesFile: "compiler:Languages\ChineseSimplified.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "创建桌面快捷方式(&D)"; GroupDescription: "附加任务:"; Flags: unchecked

[Files]
Source: "{#MyStageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Enable Viacam"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"
Name: "{group}\用户说明 (README)"; Filename: "{app}\README-Windows-2.1.4.md"
Name: "{group}\卸载 Enable Viacam"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Enable Viacam"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"; Description: "立即启动 Enable Viacam"; Flags: nowait postinstall skipifsilent
Filename: "{app}\README-Windows-2.1.4.md"; WorkingDir: "{app}"; Description: "查看用户说明 (README)"; Flags: nowait postinstall skipifsilent shellexec unchecked

[UninstallDelete]
Type: filesandordirs; Name: "{app}\zh_CN"
Type: filesandordirs; Name: "{app}\help"
Type: filesandordirs; Name: "{app}\resources"
Type: filesandordirs; Name: "{app}\doc"
