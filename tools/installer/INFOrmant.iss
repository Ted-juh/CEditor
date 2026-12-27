; INFOrmant's installer (Modus Operandi plan, step 8: "on a PC without CONspire, INFOrmant shows MIDI").
;
; tools\scripts\package-informant.ps1 builds the program and compiles this. INFOrmant is one file,
; INFOrmant.exe, with its page built in and the C++ runtime linked statically, so the installer holds
; that file, the licences and, when it was placed beside the script, the offline WebView2 installer.
;
; Its own AppId, never CONspire's or HoSTage's: Inno treats the AppId as the product, so this one is
; what Apps & features lists and what an upgrade replaces. It goes under "Modus Operandi", the
; vendor folder HoSTage's own installer uses too.
;
; Uninstalling leaves the data folder (%APPDATA%\Modus Operandi\INFOrmant): settings.json and the
; Stash's patches are the person's, and an upgrade is an uninstall and an install.

#define MyAppName "INFOrmant"
#define MyAppPublisher "Modus Operandi"
#define MyAppExeName "INFOrmant.exe"

#ifndef MyAppVersion
  #define MyAppVersion "0.1.0"
#endif

#ifndef MySourceDir
  #define MySourceDir "..\\..\\build\\informant"
#endif

#ifndef MyOutputDir
  #define MyOutputDir "..\\..\\build\\package\\installer"
#endif

#ifndef MyWebView2Installer
  #define MyWebView2Installer "thirdparty\\MicrosoftEdgeWebView2RuntimeInstallerX64.exe"
#endif

[Setup]
AppId={{C3FA8C47-E1C2-44B7-8B5D-EBAE2BC3AC35}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\{#MyAppPublisher}\{#MyAppName}
DefaultGroupName={#MyAppPublisher}\{#MyAppName}
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\{#MyAppExeName}
SetupIconFile=..\..\CE\informant\packaging\informant.ico
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
Compression=lzma2
SolidCompression=yes
OutputDir={#MyOutputDir}
OutputBaseFilename=INFOrmant-Setup-{#MyAppVersion}
PrivilegesRequired=admin
WizardStyle=modern
CloseApplications=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#MySourceDir}\{#MyAppExeName}"; DestDir: "{app}"; Flags: ignoreversion
; The About button shows all three licences (choc, libremidi and Microsoft's WebView2Loader, which
; choc builds into the program); the two vendored files go beside the program as well.
Source: "..\..\CE\thirdparty\choc\LICENSE.md"; DestDir: "{app}\licences"; DestName: "choc.txt"; Flags: ignoreversion
Source: "..\..\CE\thirdparty\libremidi\LICENSE.md"; DestDir: "{app}\licences"; DestName: "libremidi.txt"; Flags: ignoreversion
Source: "{#MyWebView2Installer}"; DestDir: "{tmp}"; DestName: "MicrosoftEdgeWebView2RuntimeInstallerX64.exe"; Flags: deleteafterinstall ignoreversion skipifsourcedoesntexist

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{tmp}\MicrosoftEdgeWebView2RuntimeInstallerX64.exe"; Parameters: "/silent /install"; StatusMsg: "Installing the Microsoft Edge WebView2 Runtime..."; Flags: runhidden waituntilterminated skipifdoesntexist; Check: WebView2Missing
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#MyAppName}}"; Flags: nowait postinstall skipifsilent

[Code]
// WebView2's own registry key: its "pv" value is the installed version, for every user or this one.
const WebView2Key = 'Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}';

function HasWebView2(Root: Integer; Key: String): Boolean;
var
  Version: String;
begin
  Result := RegQueryStringValue(Root, Key, 'pv', Version) and (Version <> '') and (Version <> '0.0.0.0');
end;

function WebView2Missing: Boolean;
begin
  Result := not (HasWebView2(HKLM, 'SOFTWARE\WOW6432Node\' + WebView2Key)
              or HasWebView2(HKLM, 'SOFTWARE\' + WebView2Key)
              or HasWebView2(HKCU, 'Software\' + WebView2Key));
end;
