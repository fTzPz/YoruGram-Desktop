; Isolated Windows acceptance package. No automatic VPN connection is started.
#define Version "0.1.4"
[Setup]
AppId={{BA70B85A-353E-463C-BD8B-1D38A0D88CB0}
AppName=AriVPN System Test
AppVersion={#Version}
DefaultDirName={autopf}\AriVPN
DisableDirPage=yes
DefaultGroupName=AriVPN System Test
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
Compression=lzma2
SolidCompression=yes
OutputDir=artifacts
OutputBaseFilename=AriVPN-System-Test-Setup-x64
LicenseFile=..\LICENSE
UninstallDisplayIcon={app}\AriVPN.exe
CloseApplications=yes
AppMutex=AriVPN.System.Client

[Files]
Source: "Install-System-Service.ps1"; Flags: dontcopy
Source: "dist\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\AriVPN"; Filename: "{app}\AriVPN.exe"

[Code]
function Command(const Arguments: String; var Code: Integer): Boolean;
begin
  Result := Exec(ExpandConstant('{sys}\sc.exe'), Arguments, '', SW_HIDE, ewWaitUntilTerminated, Code) and (Code = 0);
end;

function StopAndRecover(): Boolean;
var Code, Attempt: Integer;
begin
  Command('stop AriVPNSystemTunnel', Code);
  Result := False;
  for Attempt := 1 to 30 do begin
    if Exec(ExpandConstant('{app}\AriVPNService.exe'), '--recover-network', '', SW_HIDE, ewWaitUntilTerminated, Code) and (Code = 0) then begin
      Result := True;
      Exit;
    end;
    Sleep(200);
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var Code: Integer;
begin
  Result := '';
  ExtractTemporaryFile('Install-System-Service.ps1');
  if not Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
    '-NoProfile -NonInteractive -ExecutionPolicy Bypass -File "' + ExpandConstant('{tmp}\Install-System-Service.ps1') + '" -Action Prepare',
    '', SW_HIDE, ewWaitUntilTerminated, Code) or (Code <> 0) then begin
    Result := 'The existing installation has unsafe permissions or paths. No service code was run. Use a clean Program Files\AriVPN installation with administrator/system ownership.';
    Exit;
  end;
  if FileExists(ExpandConstant('{app}\AriVPNService.exe')) then begin
    if not StopAndRecover() then
      Result := 'AriVPN could not stop the old service and recover the network. The existing installation was preserved. Close AriVPN and retry as administrator.';
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var Code: Integer;
begin
  if CurStep = ssPostInstall then
    if not Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
      '-NoProfile -NonInteractive -ExecutionPolicy Bypass -File "' + ExpandConstant('{app}\Install-System-Service.ps1') + '" -Action Install',
      '', SW_HIDE, ewWaitUntilTerminated, Code) or (Code <> 0) then
      RaiseException('Could not install the AriVPN service. No tunnel was started. Keep the files for network recovery.');
end;

function InitializeUninstall(): Boolean;
var Code: Integer;
begin
  Result := StopAndRecover();
  if Result then begin
    Result := Command('delete AriVPNSystemTunnel', Code);
    if Code = 1060 then Result := True;
  end;
  if not Result then
    MsgBox('Network recovery or service removal failed. Files will be kept. Retry as administrator after closing AriVPN. Do not delete the service files manually while protection is active.', mbError, MB_OK);
end;
