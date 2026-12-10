param([ValidateSet('Prepare', 'Install', 'Remove')][string]$Action = 'Install')
$ErrorActionPreference = 'Stop'
$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = New-Object Security.Principal.WindowsPrincipal($identity)
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw 'An administrator must install or remove the system service.'
}
$programFiles = [Environment]::GetFolderPath('ProgramFiles')
$expected = Join-Path $programFiles 'AriVPN'
$installer = New-Object Security.Principal.NTAccount('NT SERVICE\TrustedInstaller')
$trustedSids = @('S-1-5-18', 'S-1-5-32-544', $installer.Translate([Security.Principal.SecurityIdentifier]).Value)
function Assert-TrustedItem([string]$Path) {
    $item = Get-Item -LiteralPath $Path -Force
    if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Reparse points are not permitted in the privileged installation.' }
    $acl = Get-Acl -LiteralPath $Path
    $owner = $acl.GetOwner([Security.Principal.SecurityIdentifier]).Value
    if ($owner -notin $trustedSids) { throw 'An installation item has an untrusted owner; no privileged code will run.' }
    $write = [Security.AccessControl.FileSystemRights]::Write -bor [Security.AccessControl.FileSystemRights]::Delete -bor
        [Security.AccessControl.FileSystemRights]::DeleteSubdirectoriesAndFiles -bor [Security.AccessControl.FileSystemRights]::ChangePermissions -bor
        [Security.AccessControl.FileSystemRights]::TakeOwnership
    foreach ($rule in $acl.GetAccessRules($true, $true, [Security.Principal.SecurityIdentifier])) {
        if ($rule.AccessControlType -eq 'Allow' -and -not ($rule.PropagationFlags -band [Security.AccessControl.PropagationFlags]::InheritOnly) -and
            ($rule.FileSystemRights -band $write) -and $rule.IdentityReference.Value -notin $trustedSids) {
            throw 'The privileged installation is writable by a non-system account; installation stopped.'
        }
    }
}
function Assert-TrustedTree {
    Assert-TrustedItem $programFiles
    if (-not (Test-Path -LiteralPath $expected)) { return }
    $pending = New-Object 'Collections.Generic.Stack[string]'
    $pending.Push($expected)
    while ($pending.Count) {
        $path = $pending.Pop()
        Assert-TrustedItem $path
        if ((Get-Item -LiteralPath $path -Force).PSIsContainer) {
            foreach ($child in (Get-ChildItem -LiteralPath $path -Force)) { $pending.Push($child.FullName) }
        }
    }
}
Assert-TrustedTree
if ($Action -eq 'Prepare') { return }
if ([IO.Path]::GetFullPath($PSScriptRoot).TrimEnd('\') -ine $expected.TrimEnd('\')) {
    throw 'The experimental service must be installed in Program Files\AriVPN.'
}
$exe = Join-Path $expected 'AriVPNService.exe'
$name = 'AriVPNSystemTunnel'
$existing = Get-Service -Name $name -ErrorAction SilentlyContinue
if ($existing) {
    Stop-Service -Name $name -ErrorAction Stop
    $existing.WaitForStatus('Stopped', [TimeSpan]::FromSeconds(10))
}
& $exe --recover-network
if ($LASTEXITCODE -ne 0) { throw 'Network recovery failed. The service and files were preserved.' }
if ($existing) {
    & (Join-Path $env:SystemRoot 'System32\sc.exe') delete $name | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'The old service could not be removed.' }
    $existing.Dispose()
    for ($i = 0; $i -lt 50; $i++) {
        $check = Get-Service -Name $name -ErrorAction SilentlyContinue
        if (-not $check) { break }
        $check.Dispose()
        Start-Sleep -Milliseconds 100
    }
}
if ($Action -eq 'Install') {
    if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { throw 'The service binary is missing.' }
    # New-Service passes the literal quoted binary path to CreateService; no shell re-parsing.
    $service = New-Service -Name $name -BinaryPathName ('"' + $exe + '"') -StartupType Automatic -DependsOn BFE `
        -DisplayName 'AriVPN System Tunnel (Test)' -Description 'Experimental isolated AriVPN network service.'
    $service.Dispose()
    & (Join-Path $env:SystemRoot 'System32\sc.exe') privs $name 'SeChangeNotifyPrivilege/SeImpersonatePrivilege/SeLoadDriverPrivilege' | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'Could not restrict service privileges. No tunnel was started.' }
    & (Join-Path $env:SystemRoot 'System32\sc.exe') sidtype $name unrestricted | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'Could not configure the service SID. No tunnel was started.' }
    Start-Service -Name $name
}
