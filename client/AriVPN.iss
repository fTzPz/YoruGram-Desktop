#define Version "0.1.2"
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
