; Inno Setup script for the Windows installer (built by .github/workflows/windows.yml).
; iscc /DAppVersion=0.1.0 /DSourceDir=<staged folder> /DOutputName=<file name without .exe> /DOutputDir=<dir> windows-installer.iss

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #error SourceDir must be defined
#endif
#ifndef OutputName
  #define OutputName "Kitwerk-setup"
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif

[Setup]
; Never change the AppId: it is how a new version finds and replaces the old one
AppId={{B3D94E17-6A2C-4F58-8E0B-71C5D2A9F364}
AppName=Kitwerk
AppVersion={#AppVersion}
AppPublisher=SoftComputing
DefaultDirName={autopf}\Kitwerk
DefaultGroupName=Kitwerk
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\Kitwerk.exe
OutputDir={#OutputDir}
OutputBaseFilename={#OutputName}
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequiredOverridesAllowed=dialog
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; Flags: unchecked

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Kitwerk"; Filename: "{app}\Kitwerk.exe"
Name: "{group}\Uninstall Kitwerk"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Kitwerk"; Filename: "{app}\Kitwerk.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Kitwerk.exe"; Description: "Launch Kitwerk"; Flags: nowait postinstall skipifsilent
