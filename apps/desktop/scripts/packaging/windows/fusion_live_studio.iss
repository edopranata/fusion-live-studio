; Installer of Fusion Live Studio for Windows (x64), built by package.ps1 with Inno Setup 6:
;   ISCC /DAppVersion=<x.y.z> /DSourceDir=<application folder> /DOutputDir=<dist> /DRepoDir=<repository>
;        [/DAppUrl=<project page>]
; Installs for all users (Program Files) or, when the user chooses, for the current user only.

#ifndef AppVersion
  #error AppVersion is required
#endif

[Setup]
; Never change AppId: Windows recognizes installed versions (upgrades, uninstall) by it.
AppId={{8C1F4E2A-5B7D-4C39-9E61-2F0A7D3B9C54}
AppName=Fusion Live Studio
AppVersion={#AppVersion}
AppVerName=Fusion Live Studio {#AppVersion}
AppPublisher=Fusion Live Studio contributors
#ifdef AppUrl
AppPublisherURL={#AppUrl}
AppSupportURL={#AppUrl}
#endif
DefaultDirName={autopf}\Fusion Live Studio
DefaultGroupName=Fusion Live Studio
DisableProgramGroupPage=yes
LicenseFile={#RepoDir}\LICENSE
OutputDir={#OutputDir}
OutputBaseFilename=FusionLiveStudio-{#AppVersion}-Windows-x64-Setup
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog
Compression=lzma2/max
SolidCompression=yes
LZMAUseSeparateProcess=yes
WizardStyle=modern
; Icon of the installer itself (the program carries the same icon in its resources).
SetupIconFile={#SourcePath}..\..\..\app\resources\icon\FusionLiveStudio.ico
UninstallDisplayIcon={app}\FusionLiveStudio.exe
UninstallDisplayName=Fusion Live Studio {#AppVersion}
CloseApplications=yes

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[InstallDelete]
; An update replaces the plugin and QML folders, so no plugin of an older version stays
; behind (only these folders: the user may have chosen a folder that holds other files).
Type: filesandordirs; Name: "{app}\lib"
Type: filesandordirs; Name: "{app}\qml"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\Fusion Live Studio"; Filename: "{app}\FusionLiveStudio.exe"
Name: "{autodesktop}\Fusion Live Studio"; Filename: "{app}\FusionLiveStudio.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\FusionLiveStudio.exe"; Description: "{cm:LaunchProgram,Fusion Live Studio}"; Flags: nowait postinstall skipifsilent
