#define MyAppShortName "Unigram"
#define MyAppName "Unigram Desktop"
#define MyAppPublisher "Unigram LLC"
#define MyAppURL "https://github.com/MrTeeett/Progect-NX-Desktop"
#define MyAppExeName "Unigram.exe"
#define MyAppId "B6497ECA-5689-5669-B539-5CE6C2284250"
#define CurrentYear GetDateTimeString('yyyy','','')
#ifndef MyWebView2Installer
  #error Supply the architecture-matched Evergreen Standalone Installer as MyWebView2Installer
#endif

[Setup]
; NOTE: The value of AppId uniquely identifies this application.
; Do not use the same AppId value in installers for other applications.
; (To generate a new GUID, click Tools | Generate GUID inside the IDE.)
AppId={{{#MyAppId}}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppCopyright={#MyAppPublisher} {#CurrentYear}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
AppUpdatesURL={#MyAppURL}
DefaultDirName={userappdata}\UnigramDesktop
DefaultGroupName={#MyAppName}
AllowNoIcons=yes
OutputDir={#ReleasePath}
SetupIconFile={#SourcePath}..\Resources\art\icon256.ico
UninstallDisplayName={#MyAppName}
UninstallDisplayIcon={app}\Unigram.exe
Compression=lzma
CompressionThreads=2
LZMANumBlockThreads=1
SolidCompression=yes
DisableStartupPrompt=yes
PrivilegesRequired=lowest
VersionInfoVersion={#MyAppVersion}.0
CloseApplications=force
DisableDirPage=no
DisableProgramGroupPage=no
WizardStyle=modern
#ifndef UnigramDebugBuild
SignTool=sha256
#endif
MinVersion=10.0.19041

#ifndef MyOutputBaseFilename
  #if MyBuildTarget == "winarm"
    #define MyOutputBaseFilename "tsetup-arm64." + MyAppVersionFull
  #elif MyBuildTarget == "win64"
    #define MyOutputBaseFilename "tsetup-x64." + MyAppVersionFull
  #else
    #define MyOutputBaseFilename "tsetup." + MyAppVersionFull
  #endif
#endif
OutputBaseFilename={#MyOutputBaseFilename}

#if MyBuildTarget == "winarm"
  ArchitecturesAllowed="arm64"
  #define ArchModulesFolder "arm64"
  AppVerName={#MyAppName} {#MyAppVersion} arm64
#elif MyBuildTarget == "win64"
  ArchitecturesAllowed="x64compatible"
  ArchitecturesInstallIn64BitMode="x64compatible"
  #define ArchModulesFolder "x64"
  AppVerName={#MyAppName} {#MyAppVersion} 64bit
#else
  #define ArchModulesFolder "x86"
  AppVerName={#MyAppName} {#MyAppVersion} 32bit
#endif

#define ModulesFolder "modules\" + ArchModulesFolder

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "it";      MessagesFile: "compiler:Languages\Italian.isl"
Name: "es";      MessagesFile: "compiler:Languages\Spanish.isl"
Name: "de";      MessagesFile: "compiler:Languages\German.isl"
Name: "nl";      MessagesFile: "compiler:Languages\Dutch.isl"
Name: "pt_BR";   MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"
Name: "ru";      MessagesFile: "compiler:Languages\Russian.isl"
Name: "fr";      MessagesFile: "compiler:Languages\French.isl"
Name: "ua";      MessagesFile: "compiler:Languages\Ukrainian.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#ReleasePath}\Unigram.exe"; DestDir: "{app}"; Flags: ignoreversion
#ifndef UnigramDebugBuild
Source: "{#ReleasePath}\Updater.exe"; DestDir: "{app}"; Flags: ignoreversion
#endif
Source: "{#ReleasePath}\{#ModulesFolder}\TelegramWidgetHelper.exe"; DestDir: "{app}\{#ModulesFolder}"; Flags: ignoreversion
Source: "{#MyWebView2Installer}"; DestName: "Unigram-WebView2-Setup.exe"; Flags: dontcopy nocompression
Source: "{#ReleasePath}\dependencies.json"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
#if MyBuildTarget != "win"
Source: "{#ReleasePath}\unigram_gguf.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#ReleasePath}\unigram-xray\libXray.dll"; DestDir: "{app}\unigram-xray"; Flags: ignoreversion
Source: "{#ReleasePath}\unigram-xray\libxray-MIT.txt"; DestDir: "{app}\unigram-xray"; Flags: ignoreversion
Source: "{#ReleasePath}\unigram-xray\xray-core-MPL-2.0.txt"; DestDir: "{app}\unigram-xray"; Flags: ignoreversion
Source: "{#ReleasePath}\unigram-xray\xray-NOTICE.txt"; DestDir: "{app}\unigram-xray"; Flags: ignoreversion
Source: "{#ReleasePath}\unigram_gguf_avx2.dll"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
Source: "{#ReleasePath}\unigram_whisper_avx2.dll"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
#endif
#if MyBuildTarget != "winarm"
Source: "{#ReleasePath}\{#ModulesFolder}\d3d\d3dcompiler_47.dll"; DestDir: "{app}\{#ModulesFolder}\d3d"; Flags: ignoreversion skipifsourcedoesntexist
#endif
; NOTE: Don't use "Flags: ignoreversion" on any shared system files

[Icons]
Name: "{group}\{#MyAppShortName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\{cm:UninstallProgram,{#MyAppShortName}}"; Filename: "{uninstallexe}"
Name: "{userdesktop}\{#MyAppShortName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppShortName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
Type: files; Name: "{app}\data"
Type: files; Name: "{app}\data_config"
Type: files; Name: "{app}\log.txt"
Type: files; Name: "{app}\log_start0.txt"
Type: files; Name: "{app}\log_start1.txt"
Type: files; Name: "{app}\log_start2.txt"
Type: files; Name: "{app}\log_start3.txt"
Type: files; Name: "{app}\log_start4.txt"
Type: files; Name: "{app}\log_start5.txt"
Type: files; Name: "{app}\log_start6.txt"
Type: files; Name: "{app}\log_start7.txt"
Type: files; Name: "{app}\log_start8.txt"
Type: files; Name: "{app}\log_start9.txt"
Type: filesandordirs; Name: "{app}\DebugLogs"
Type: filesandordirs; Name: "{app}\tupdates"
Type: filesandordirs; Name: "{app}\tdata"
Type: filesandordirs; Name: "{app}\tcache"
Type: filesandordirs; Name: "{app}\tdumps"
Type: filesandordirs; Name: "{app}\modules"
Type: dirifempty; Name: "{app}"
Type: files; Name: "{userappdata}\{#MyAppName}\data"
Type: files; Name: "{userappdata}\{#MyAppName}\data_config"
Type: files; Name: "{userappdata}\{#MyAppName}\log.txt"
Type: files; Name: "{userappdata}\{#MyAppName}\log_start0.txt"
Type: files; Name: "{userappdata}\{#MyAppName}\log_start1.txt"
Type: files; Name: "{userappdata}\{#MyAppName}\log_start2.txt"
Type: files; Name: "{userappdata}\{#MyAppName}\log_start3.txt"
Type: files; Name: "{userappdata}\{#MyAppName}\log_start4.txt"
Type: files; Name: "{userappdata}\{#MyAppName}\log_start5.txt"
Type: files; Name: "{userappdata}\{#MyAppName}\log_start6.txt"
Type: files; Name: "{userappdata}\{#MyAppName}\log_start7.txt"
Type: files; Name: "{userappdata}\{#MyAppName}\log_start8.txt"
Type: files; Name: "{userappdata}\{#MyAppName}\log_start9.txt"
Type: filesandordirs; Name: "{userappdata}\{#MyAppName}\DebugLogs"
Type: filesandordirs; Name: "{userappdata}\{#MyAppName}\tupdates"
Type: filesandordirs; Name: "{userappdata}\{#MyAppName}\tdata"
Type: filesandordirs; Name: "{userappdata}\{#MyAppName}\tcache"
Type: filesandordirs; Name: "{userappdata}\{#MyAppName}\tdumps"
Type: filesandordirs; Name: "{userappdata}\{#MyAppName}\modules"
Type: dirifempty; Name: "{userappdata}\{#MyAppName}"

[Code]
function HasWebView2At(Root: Integer): Boolean;
var
  Value: String;
  Version: Int64;
begin
  Result := RegQueryStringValue(Root,
    'Software\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}',
    'pv', Value) and StrToVersion(Value, Version) and (Version > 0);
end;

function HasWebView2: Boolean;
begin
  Result := HasWebView2At(HKCU) or HasWebView2At(HKLM32);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ResultCode: Integer;
begin
  Result := '';
  if HasWebView2 then Exit;
  ExtractTemporaryFile('Unigram-WebView2-Setup.exe');
  if not Exec(ExpandConstant('{tmp}\Unigram-WebView2-Setup.exe'),
    '/silent /install', '', SW_HIDE, ewWaitUntilTerminated, ResultCode) then
  begin
    Result := 'Could not start the bundled Microsoft WebView2 installer.';
    Exit;
  end;
  Log(Format('WebView2 installer exit code: %d', [ResultCode]));
  if not HasWebView2 then
    Result := Format('Microsoft WebView2 installation failed (code %d). Unigram has not been installed.', [ResultCode]);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var ResultCode: Integer;
begin
  if CurUninstallStep = usUninstall then
  begin
    Exec(ExpandConstant('{app}\{#MyAppExeName}'), '-cleanup', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  end;
end;

const CSIDL_DESKTOPDIRECTORY = $0010;
      CSIDL_COMMON_DESKTOPDIRECTORY = $0019;

procedure CurStepChanged(CurStep: TSetupStep);
var ResultCode: Integer;
    HasOldKey: Boolean;
    HasNewKey: Boolean;
    HasOldLnk: Boolean;
    HasNewLnk: Boolean;
    UserDesktopLnk: String;
    CommonDesktopLnk: String;
begin
  if CurStep = ssPostInstall then
  begin
    HasNewKey := RegKeyExists(HKEY_CURRENT_USER, 'Software\Wow6432Node\Microsoft\Windows\CurrentVersion\Uninstall\{{#MyAppId}}_is1') or RegKeyExists(HKEY_CURRENT_USER, 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{{#MyAppId}}_is1');
    HasOldKey := RegKeyExists(HKEY_LOCAL_MACHINE, 'SOFTWARE\Wow6432Node\Microsoft\Windows\CurrentVersion\Uninstall\{{#MyAppId}}_is1') or RegKeyExists(HKEY_LOCAL_MACHINE, 'SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\{{#MyAppId}}_is1');
    UserDesktopLnk := ExpandFileName(GetShellFolderByCSIDL(CSIDL_DESKTOPDIRECTORY, False) + '\{#MyAppShortName}.lnk');
    CommonDesktopLnk := ExpandFileName(GetShellFolderByCSIDL(CSIDL_COMMON_DESKTOPDIRECTORY, False) + '\{#MyAppShortName}.lnk');
    HasNewLnk := FileExists(UserDesktopLnk);
    HasOldLnk := FileExists(CommonDesktopLnk) and (UserDesktopLnk <> CommonDesktopLnk);
    if (HasOldKey and HasNewKey) or (HasOldLnk and HasNewLnk) then
    begin
      if (GetWindowsVersion >= $06000000) then // Vista or later
        ShellExec('runas', ExpandConstant('{app}\{#MyAppExeName}'), '-fixprevious', '', SW_SHOW, ewWaitUntilTerminated, ResultCode)
      else
        ShellExec('', ExpandConstant('{app}\{#MyAppExeName}'), '-fixprevious', '', SW_SHOW, ewWaitUntilTerminated, ResultCode);
    end;
  end;
end;
