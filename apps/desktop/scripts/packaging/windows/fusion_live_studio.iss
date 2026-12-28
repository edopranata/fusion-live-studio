; Installer of Fusion Live Studio for Windows (x64), built by package.ps1 with Inno Setup 6:
;   ISCC /DAppVersion=<x.y.z> /DSourceDir=<application folder> /DOutputDir=<dist> /DRepoDir=<repository>
;        [/DAppUrl=<project page>]
; Installs for all users (Program Files) or, when the user chooses, for the current user only.

#ifndef AppVersion
  #error AppVersion is required
#endif

; NDI's short link to its current NDI 6 Runtime installer for Windows (also used by the
; application's "Get NDI Runtime").
#define NdiRuntimeUrl "https://ndi.link/NDIRedistV6"
#define NdiRuntimeFile "NDI 6 Runtime.exe"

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
; The NDI runtime is proprietary and never part of this installer: when it is missing, the
; user may let Setup download NDI's own free runtime installer from NDI, which then shows
; NDI's license. Only offered when no NDI 6 runtime is installed.
Name: "ndiruntime"; Description: "Download and install the NDI Runtime (free, from ndi.video; needed for NDI input and output)"; GroupDescription: "NDI:"; Flags: unchecked; Check: not NdiRuntimeInstalled

[InstallDelete]
; An update replaces the plugin and QML folders, so no plugin of an older version stays
; behind (only these folders: the user may have chosen a folder that holds other files).
Type: filesandordirs; Name: "{app}\lib"
Type: filesandordirs; Name: "{app}\qml"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Excludes: "fusion_vcam.dll"; Flags: ignoreversion recursesubdirs createallsubdirs
; The virtual camera "Fusion Live Studio" (Windows 11): a COM component that Windows' camera
; service loads, registered for the machine (only when installing for all users; a
; per-user install has no virtual camera). While an application uses the camera, the
; service holds the file: then it is replaced or removed at the next restart.
Source: "{#SourceDir}\fusion_vcam.dll"; DestDir: "{app}"; Flags: ignoreversion regserver restartreplace uninsrestartdelete; Check: IsAdminInstallMode

[Icons]
Name: "{autoprograms}\Fusion Live Studio"; Filename: "{app}\FusionLiveStudio.exe"
Name: "{autodesktop}\Fusion Live Studio"; Filename: "{app}\FusionLiveStudio.exe"; Tasks: desktopicon

[Run]
; NDI's installer, not silent: it shows NDI's license and asks for elevation itself.
Filename: "{tmp}\{#NdiRuntimeFile}"; StatusMsg: "Installing the NDI Runtime..."; Tasks: ndiruntime; Flags: shellexec waituntilterminated; Check: NdiRuntimeDownloaded
Filename: "{app}\FusionLiveStudio.exe"; Description: "{cm:LaunchProgram,Fusion Live Studio}"; Flags: nowait postinstall skipifsilent

[Code]
var
  NdiDownloadPage: TDownloadWizardPage;

// An NDI 6 runtime registers its folder in NDI_RUNTIME_DIR_V6 (NDI Runtime and NDI Tools).
// Removing NDI Tools deletes that variable even when the NDI Runtime stays, so the standard
// folders are looked at too (the application does the same).
function NdiRuntimeInstalled: Boolean;
var
  Folder: String;
begin
  Folder := GetEnv('NDI_RUNTIME_DIR_V6');
  Result := ((Folder <> '') and FileExists(AddBackslash(Folder) + 'Processing.NDI.Lib.x64.dll'))
    or FileExists(ExpandConstant('{commonpf64}\NDI\NDI 6 Runtime\v6\Processing.NDI.Lib.x64.dll'))
    or FileExists(ExpandConstant('{commonpf64}\NDI\NDI 6 Tools\Runtime\Processing.NDI.Lib.x64.dll'));
end;

function NdiRuntimeDownloaded: Boolean;
begin
  Result := FileExists(ExpandConstant('{tmp}\{#NdiRuntimeFile}'));
end;

procedure InitializeWizard;
begin
  NdiDownloadPage := CreateDownloadPage('Downloading the NDI Runtime',
    'Setup is downloading the NDI Runtime from ndi.video.', nil);
end;

// The download happens when the user starts the installation; a failed download does not
// stop it: Fusion Live Studio works without NDI and offers "Get NDI Runtime" later.
function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if (CurPageID = wpReady) and WizardIsTaskSelected('ndiruntime') then begin
    NdiDownloadPage.Clear;
    NdiDownloadPage.Add('{#NdiRuntimeUrl}', '{#NdiRuntimeFile}', '');
    NdiDownloadPage.Show;
    try
      try
        NdiDownloadPage.Download;
      except
        if not NdiDownloadPage.AbortedByUser then
          SuppressibleMsgBox('The NDI Runtime could not be downloaded (' + GetExceptionMessage + ').' + #13#10#13#10 +
            'Fusion Live Studio is installed without it. Get it later with "Get NDI Runtime" in Fusion Live Studio, or from ndi.video.',
            mbInformation, MB_OK, IDOK);
      end;
    finally
      NdiDownloadPage.Hide;
    end;
  end;
end;
