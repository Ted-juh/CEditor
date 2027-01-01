; HostProductTemplate.iss — the generated Hostage product's installer.
;
; One template for every Host Project: tools/scripts/build-host-product.mjs stages the built
; targets and compiles this with /D switches carrying the project's manifest. Every define is
; #ifndef-guarded (the CONspire.iss convention) so the template also compiles by hand with
; defaults, which is how you debug it without the pipeline in the way.
;
; The AppId comes from the manifest and NOWHERE else. It is minted once per project and pinned;
; Inno treats a changed AppId as a different product, so this is the line between "an upgrade"
; and "two half-installed rack products fighting over shortcuts".

#ifndef MyAppName
  #define MyAppName "Hostage"
#endif
#ifndef MyAppVersion
  #define MyAppVersion "0.1.0"
#endif
#ifndef MyAppPublisher
  #define MyAppPublisher ""
#endif
#ifndef MyAppId
  #define MyAppId "6D2C4E86-0000-4000-8000-000000000000"
#endif
#ifndef MyAppExeName
  #define MyAppExeName "Hostage.exe"
#endif
#ifndef MyVst3BundleName
  #define MyVst3BundleName "Hostage.vst3"
#endif
#ifndef MySetupBase
  #define MySetupBase "Hostage"
#endif
#ifndef MySourceDir
  #define MySourceDir "..\\..\\build\\host-product\\stage"
#endif
#ifndef MyOutputDir
  #define MyOutputDir "..\\..\\build\\host-product\\installer"
#endif
; String flags, deliberately: ISCC /D passes strings, and mixing a string /D with an integer
; #ifndef default would make the comparisons below type-dependent on how the build was invoked.
#ifndef IncludeStandalone
  #define IncludeStandalone "1"
#endif
#ifndef IncludeVst3
  #define IncludeVst3 "1"
#endif
#ifndef IncludeDawPlugins
  #define IncludeDawPlugins "0"
#endif
#ifndef WindowsPrerequisitesDir
  #define WindowsPrerequisitesDir ""
#endif

[Setup]
#if MyAppId == "6CD338E9-0864-4072-894C-B4AC9BEAE5DF"
SetupIconFile=hostage.ico
#endif
AppId={{{#MyAppId}}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
#if MyAppPublisher != ""
AppPublisher={#MyAppPublisher}
#endif
#if MyAppId == "6CD338E9-0864-4072-894C-B4AC9BEAE5DF"
; HoSTage itself installs under its vendor, not where the HoSTage inside CEditor did, so neither
; uninstaller can remove the other's files. A product built with it keeps its own name's folder.
DefaultDirName={autopf}\Modus Operandi\{#MyAppName}
DefaultGroupName=Modus Operandi\{#MyAppName}
#else
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
#endif
#if IncludeStandalone == "1"
UninstallDisplayIcon={app}\{#MyAppExeName}
#endif
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
Compression=lzma2
SolidCompression=yes
DisableProgramGroupPage=yes
OutputDir={#MyOutputDir}
OutputBaseFilename={#MySetupBase}-Setup-{#MyAppVersion}
PrivilegesRequired=admin
WizardStyle=modern

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

#if IncludeStandalone == "1"
[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
#endif

[Files]
#if WindowsPrerequisitesDir != ""
Source: "{#WindowsPrerequisitesDir}\vc_redist.x64.exe"; Flags: dontcopy nocompression
Source: "{#WindowsPrerequisitesDir}\MicrosoftEdgeWebView2RuntimeInstallerX64.exe"; Flags: dontcopy nocompression
#endif
#if IncludeStandalone == "1"
; The standalone and both workers, side by side — the runtime looks for them there first.
Source: "{#MySourceDir}\Standalone\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
#endif
#if IncludeVst3 == "1"
; The VST3 bundle is a directory; both workers were staged inside it next to the module,
; which is "beside the binary" from the plug-in's point of view.
Source: "{#MySourceDir}\VST3\{#MyVst3BundleName}\*"; DestDir: "{commoncf64}\VST3\{#MyVst3BundleName}"; Flags: ignoreversion recursesubdirs createallsubdirs
#endif

#if IncludeDawPlugins == "1"
; HoSTage in a DAW: small plug-ins where every DAW looks, which start the program in {app}.
Source: "{#MySourceDir}\DawPlugins\HoSTage.vst3\*"; DestDir: "{commoncf64}\VST3\HoSTage.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#MySourceDir}\DawPlugins\HoSTage.clap"; DestDir: "{commoncf64}\CLAP"; Flags: ignoreversion
Source: "{#MySourceDir}\DawPlugins\HoSTage.lv2\*"; DestDir: "{commoncf64}\LV2\HoSTage.lv2"; Flags: ignoreversion recursesubdirs createallsubdirs

[Registry]
; Where those plug-ins find it (CE/hostage/plugin/HostageProcess.cpp).
Root: HKLM64; Subkey: "Software\Modus Operandi\HoSTage"; ValueType: string; ValueName: "Program"; ValueData: "{app}\{#MyAppExeName}"; Flags: uninsdeletekey
#endif

#if IncludeStandalone == "1"
[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent
#endif

#if MyAppId == "6CD338E9-0864-4072-894C-B4AC9BEAE5DF"
[Code]
// The HoSTage that came with CEditor installed under the same name, with the same desktop link and
// plug-in names. While it is installed, uninstalling it could take this one's shortcuts and files
// with it. So this installer stops until it is gone (Michael's clean start: the old one first).
const
  OldHostageUninstallKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{65AA2836-54F6-4465-A9E1-C2DB912EED34}_is1';

function OldHostageInstalled: Boolean;
begin
  Result := RegKeyExists(HKLM64, OldHostageUninstallKey) or RegKeyExists(HKLM32, OldHostageUninstallKey)
    or RegKeyExists(HKCU, OldHostageUninstallKey);
end;

function InitializeSetup: Boolean;
begin
  Result := not OldHostageInstalled;
  if not Result then
    SuppressibleMsgBox('The HoSTage that came with CEditor is still installed. It uses the same shortcuts and plug-in names as this one, so uninstall it first (Settings, Apps), then run this installer again.',
      mbError, MB_OK, IDOK);
end;
#endif

#if WindowsPrerequisitesDir != ""
[Code]
function InstallRuntime(FileName, Params: String; var NeedsRestart: Boolean): String;
var
  ExitCode: Integer;
begin
  Result := '';
  ExtractTemporaryFile(FileName);
  if not Exec(ExpandConstant('{tmp}\') + FileName, Params, '', SW_HIDE, ewWaitUntilTerminated, ExitCode) then
    Result := 'Could not start ' + FileName + ': ' + SysErrorMessage(ExitCode)
  else if ExitCode = 3010 then begin
    NeedsRestart := True;
    Result := 'Restart Windows to finish the runtime installation, then run HoSTage Setup again.';
  end else if ExitCode <> 0 then
    Result := Format('%s returned %d. Resolve the runtime installation error and retry.', [FileName, ExitCode]);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Version: String;
  Installed: Cardinal;
  InstalledVersion, BundledVersion: Int64;
begin
  Result := '';
  if not (RegQueryDWordValue(HKLM64, 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64', 'Installed', Installed)
      and (Installed = 1)
      and RegQueryStringValue(HKLM64, 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64', 'Version', Version)
      and StrToVersion(Copy(Version, 2, Length(Version)), InstalledVersion)
      and StrToVersion('{#GetVersionNumbersString(WindowsPrerequisitesDir + "\vc_redist.x64.exe")}', BundledVersion)
      and (InstalledVersion >= BundledVersion)) then
    Result := InstallRuntime('vc_redist.x64.exe', '/install /quiet /norestart', NeedsRestart);

  { HoSTage installs for all users, so check the machine-wide Evergreen registration. }
  if (Result = '') and not (RegQueryStringValue(HKLM32,
      'SOFTWARE\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}', 'pv', Version)
      and StrToVersion(Version, InstalledVersion) and (InstalledVersion > 0)) then
    Result := InstallRuntime('MicrosoftEdgeWebView2RuntimeInstallerX64.exe', '/silent /install', NeedsRestart);
end;
#endif
