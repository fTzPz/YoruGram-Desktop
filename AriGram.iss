#define Version "7.4.6"
#ifndef BuildConfiguration
  #define BuildConfiguration "Release"
#endif
[Setup]
AppId={{0305AD2D-E12E-4C86-B743-C3B0FF205DF7}
AppName=AriGram
AppVersion={#Version}
DefaultDirName={localappdata}\Programs\AriGram
DefaultGroupName=AriGram
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
Compression=lzma2
SolidCompression=yes
OutputDir=artifacts
OutputBaseFilename=AriGram-Setup-x64
LicenseFile=LICENSE
SetupIconFile=upstream\Telegram\Resources\art\icon256.ico
UninstallDisplayIcon={app}\AriGram.exe

[Files]
Source: "upstream\out\{#BuildConfiguration}\AriGram.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "LEGAL"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\AriGram"; Filename: "{app}\AriGram.exe"
