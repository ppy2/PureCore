; PureCore ASIO Driver - Inno Setup script
; Builds a user-mode ASIO driver installer: x64 + x86 DLLs, WinUSB (in-box),
; no kernel-mode driver and no test signing required.

#define MyAppName "PureCore ASIO Driver"
#define MyAppVersion "2.1.0"
#define MyAppPublisher "PureCore"
#define MyAppURL "https://github.com/ppy2/PureCore"
#define MyAppExeName "PureCoreASIO.dll"

[Setup]
AppId={{A7F3C1B8-2D4E-4B6A-9F1D-5E7C8D9A0B12}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
AppUpdatesURL={#MyAppURL}
DefaultDirName={autopf}\PureCore ASIO
DefaultGroupName=PureCore ASIO
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
CloseApplications=force
LicenseFile=..\..\LICENSES\GPL-3.0-or-later.txt
OutputDir=..\dist
OutputBaseFilename=PureCoreASIO-Setup-{#MyAppVersion}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName={#MyAppName}
VersionInfoVersion=2.1.0.0
VersionInfoDescription={#MyAppName} Setup
VersionInfoCompany={#MyAppPublisher}
VersionInfoProductName={#MyAppName}
VersionInfoProductVersion={#MyAppVersion}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"

[Files]
Source: "..\build\PureCoreASIO.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\PureCoreASIO32.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\PureCoreCPL.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\README.md"; DestDir: "{app}"; DestName: "README.md"; Flags: ignoreversion
Source: "..\..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "..\..\LICENSES\GPL-3.0-or-later.txt"; DestDir: "{app}"; DestName: "GPL-3.0-or-later.txt"; Flags: ignoreversion
Source: "..\..\THIRD_PARTY_LICENSES.md"; DestDir: "{app}"; DestName: "THIRD_PARTY_LICENSES.md"; Flags: ignoreversion

[Icons]
Name: "{group}\PureCore ASIO Control Panel"; Filename: "{app}\PureCoreCPL.exe"; Parameters: "--panel"
Name: "{group}\Uninstall PureCore ASIO"; Filename: "{uninstallexe}"

[Run]
Filename: "{sysnative}\regsvr32.exe"; Parameters: "/s ""{app}\PureCoreASIO.dll"""; StatusMsg: "Registering PureCore ASIO (64-bit)..."; Flags: runhidden waituntilterminated
Filename: "{syswow64}\regsvr32.exe"; Parameters: "/s ""{app}\PureCoreASIO32.dll"""; StatusMsg: "Registering PureCore ASIO (32-bit)..."; Flags: runhidden waituntilterminated

[UninstallRun]
Filename: "{sys}\taskkill.exe"; Parameters: "/IM PureCoreCPL.exe /F"; Flags: runhidden waituntilterminated; RunOnceId: "StopPureCoreCPL"
Filename: "{sysnative}\regsvr32.exe"; Parameters: "/s /u ""{app}\PureCoreASIO.dll"""; RunOnceId: "UnregisterPureCoreAsio64"; Flags: runhidden waituntilterminated
Filename: "{syswow64}\regsvr32.exe"; Parameters: "/s /u ""{app}\PureCoreASIO32.dll"""; RunOnceId: "UnregisterPureCoreAsio32"; Flags: runhidden waituntilterminated

[Code]
function InitializeSetup(): Boolean;
begin
  Result := True;
end;
