#define Version "0.1.5"
[Setup]
AppId={{E652F556-54B8-4BED-85EF-45E3C02AD11C}
AppName=AriVPN
AppVersion={#Version}
DefaultDirName={localappdata}\Programs\AriGram\AriVPN
DefaultGroupName=AriVPN
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
Compression=lzma2
SolidCompression=yes
OutputDir=artifacts
OutputBaseFilename=AriVPN-Setup-x64
LicenseFile=..\LICENSE
UninstallDisplayIcon={app}\AriVPN.exe

[Files]
Source: "dist\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\AriVPN"; Filename: "{app}\AriVPN.exe"

[Run]
Filename: "{app}\AriVPN.exe"; Description: "Open AriVPN"; Flags: nowait postinstall skipifsilent

[Code]
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Command: String;
begin
  if CurUninstallStep = usUninstall then
    if RegQueryStringValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'AriVPN', Command) then
      if CompareText(Command, '"' + ExpandConstant('{app}\AriVPN.exe') + '" --background') = 0 then
        RegDeleteValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'AriVPN');
end;
