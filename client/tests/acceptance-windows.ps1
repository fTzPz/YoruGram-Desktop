param(
    [string]$Bundle = $PSScriptRoot,
    [Parameter(Mandatory=$true)][string]$OutputDirectory,
    [switch]$SystemTunnel,
    [string]$ProfileFile = '',
    [switch]$ConfirmNetworkChanges,
    [switch]$TestCoreCrash,
    [switch]$RequireIpv6
)
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $OutputDirectory) { throw 'Choose a new acceptance output directory.' }
$null = New-Item -ItemType Directory -Path $OutputDirectory
$report = [ordered]@{
    schema = 1; time_utc = [DateTime]::UtcNow.ToString('o');
    os = [Environment]::OSVersion.VersionString; architecture = $env:PROCESSOR_ARCHITECTURE;
    basic_passed = $false; system_ipv4_candidate_passed = $false; ipv6_route_present = $false;
    ipv6_https_passed = $false; core_crash_blocked = $false;
    routes_restored = $false; dns_restored = $false; failure = $null
}
function Run-Check([string]$Name) {
    $path = Join-Path $Bundle $Name
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing acceptance executable: $Name" }
    & $path 2>&1 | Out-File -LiteralPath (Join-Path $OutputDirectory ($Name + '.log')) -Encoding utf8
    if ($LASTEXITCODE -ne 0) { throw "Acceptance executable failed: $Name" }
}
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class AriVpnPipePeer {
  [DllImport("kernel32.dll", SetLastError=true)]
  public static extern bool GetNamedPipeServerProcessId(IntPtr pipe, out uint pid);
}
'@
function Read-Exactly($Stream, [int]$Length, [DateTime]$Deadline) {
    $data = New-Object byte[] $Length
    $offset = 0
    while ($offset -lt $Length) {
        $remaining = [int]($Deadline - [DateTime]::UtcNow).TotalMilliseconds
        if ($remaining -le 0) { $Stream.Dispose(); throw 'The service response deadline expired.' }
        $read = $Stream.ReadAsync($data, $offset, $Length - $offset)
        if (-not $read.Wait($remaining)) { $Stream.Dispose(); throw 'The service response deadline expired.' }
        $count = $read.GetAwaiter().GetResult()
        if ($count -eq 0) { throw 'The service closed the response.' }
        $offset += $count
    }
    return ,$data
}
function Write-Within($Stream, [byte[]]$Data, [DateTime]$Deadline) {
    $remaining = [int]($Deadline - [DateTime]::UtcNow).TotalMilliseconds
    if ($remaining -le 0) { $Stream.Dispose(); throw 'The service request deadline expired.' }
    $write = $Stream.WriteAsync($Data, 0, $Data.Length)
    if (-not $write.Wait($remaining)) { $Stream.Dispose(); throw 'The service request deadline expired.' }
    $write.GetAwaiter().GetResult()
}
function Service-Request($Request) {
    $pipe = New-Object IO.Pipes.NamedPipeClientStream('.', 'AriVPN.Service.v1', [IO.Pipes.PipeDirection]::InOut, [IO.Pipes.PipeOptions]::Asynchronous, [Security.Principal.TokenImpersonationLevel]::Identification)
    try {
        $pipe.Connect(3000)
        $service = Get-CimInstance -ClassName Win32_Service -Filter "Name='AriVPNSystemTunnel'"
        [uint32]$serverPid = 0
        if (-not $service -or $service.State -ne 'Running' -or
            -not [AriVpnPipePeer]::GetNamedPipeServerProcessId($pipe.SafePipeHandle.DangerousGetHandle(), [ref]$serverPid) -or
            $serverPid -ne $service.ProcessId -or $serverPid -eq 0) { throw 'The pipe server is not the installed running service.' }
        $bytes = [Text.Encoding]::UTF8.GetBytes(($Request | ConvertTo-Json -Compress -Depth 8))
        if ($bytes.Length -gt 16384) { throw 'The request exceeds the protocol limit.' }
        $header = [BitConverter]::GetBytes([uint32]$bytes.Length)
        if ([BitConverter]::IsLittleEndian) { [Array]::Reverse($header) }
        $deadline = [DateTime]::UtcNow.AddSeconds(5)
        try {
            Write-Within $pipe $header $deadline
            Write-Within $pipe $bytes $deadline
        } finally { [Array]::Clear($bytes, 0, $bytes.Length) }
        $header = Read-Exactly $pipe 4 $deadline
        if ([BitConverter]::IsLittleEndian) { [Array]::Reverse($header) }
        $length = [BitConverter]::ToUInt32($header, 0)
        if ($length -eq 0 -or $length -gt 16384) { throw 'Invalid response length.' }
        return ([Text.Encoding]::UTF8.GetString((Read-Exactly $pipe $length $deadline)) | ConvertFrom-Json)
    } finally { $pipe.Dispose() }
}
function Routes-Snapshot {
    return (@(Get-NetRoute | Select-Object InterfaceIndex, DestinationPrefix, NextHop, RouteMetric |
        Sort-Object InterfaceIndex, DestinationPrefix, NextHop, RouteMetric) | ConvertTo-Json -Compress)
}
function Dns-Snapshot {
    return (@(Get-DnsClientServerAddress | Select-Object InterfaceIndex, AddressFamily, ServerAddresses |
        Sort-Object InterfaceIndex, AddressFamily) | ConvertTo-Json -Compress -Depth 4)
}
function Plain-Https([int]$TimeoutSeconds = 5, [string]$Address = 'https://1.1.1.1/cdn-cgi/trace') {
    Add-Type -AssemblyName System.Net.Http
    $handler = New-Object Net.Http.HttpClientHandler
    $handler.UseProxy = $false
    $client = New-Object Net.Http.HttpClient($handler)
    $client.Timeout = [TimeSpan]::FromSeconds($TimeoutSeconds)
    try {
        $response = $client.GetAsync($Address).GetAwaiter().GetResult()
        return $response.IsSuccessStatusCode
    } catch { return $false } finally { $client.Dispose(); $handler.Dispose() }
}
$attempted = $false
try {
    Run-Check 'arivpn_client_test.exe'
    Run-Check 'arivpn_service_protocol_test.exe'
    Run-Check 'arivpn_service_recovery_test.exe'
    Run-Check 'arivpn_service_probe_epoch_test.exe'
    Run-Check 'arivpn_cloud_test.exe'
    $exe = Join-Path $Bundle 'AriVPN.exe'
    $preview = Join-Path $OutputDirectory 'empty-window.png'
    $process = Start-Process -FilePath $exe -ArgumentList @('--render-preview', ('"' + $preview + '"')) -PassThru
    if (-not $process.WaitForExit(15000)) { $process.Kill(); throw 'The preview did not exit.' }
    if ($process.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $preview)) { throw 'The empty UI preview failed.' }
    $report.exe_sha256 = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash.ToLowerInvariant()
    $report.authenticode = (Get-AuthenticodeSignature -LiteralPath $exe).Status.ToString()
    $report.basic_passed = $true
    if ($SystemTunnel) {
        if (-not $ConfirmNetworkChanges -or -not $ProfileFile) { throw 'System acceptance requires -ConfirmNetworkChanges and an owner-controlled VLESS test profile.' }
        $installed = Get-Service -Name 'AriVPNSystemTunnel' -ErrorAction Stop
        try {
            if ($installed.StartType -ne 'Automatic' -or 'BFE' -notin @($installed.ServicesDependedOn.Name)) {
                throw 'System acceptance requires an automatic service with an explicit BFE dependency.'
            }
        } finally { $installed.Dispose() }
        $status = Service-Request @{ version = 1; operation = 'status' }
        if ($status.state -ne 'idle' -or $status.guard) { throw 'A prior connection or recovery must be finished first.' }
        $beforeRoutes = Routes-Snapshot; $beforeDns = Dns-Snapshot
        $uri = [IO.File]::ReadAllText((Resolve-Path -LiteralPath $ProfileFile)).Trim()
        if ($uri.Length -gt 4096 -or -not $uri.StartsWith('vless://')) { throw 'Use a single test VLESS URI file; it is never copied into the report.' }
        $attempted = $true
        $status = Service-Request @{ version = 1; operation = 'connect'; uri = $uri;
            expires_at = [DateTimeOffset]::UtcNow.ToUnixTimeSeconds() + 900; prefixes = @('0.0.0.0/0', '::/0') }
        $uri = $null
        for ($i = 0; $i -lt 20 -and $status.state -ne 'ready'; $i++) {
            Start-Sleep -Seconds 1
            $status = Service-Request @{ version = 1; operation = 'status' }
            if ($status.state -eq 'blocked') { throw ('The tunnel stopped with protection active: ' + $status.error) }
        }
        if ($status.state -ne 'ready' -or -not $status.guard) { throw 'TUN HTTPS readiness was not confirmed.' }
        $adapter = Get-NetAdapter -Name 'AriVPN System' -ErrorAction Stop
        foreach ($prefix in @('0.0.0.0/0', '::/0')) {
            if (-not (Get-NetRoute -InterfaceIndex $adapter.ifIndex -DestinationPrefix $prefix -ErrorAction SilentlyContinue)) {
                throw ('Required route is missing: ' + $prefix)
            }
        }
        $dns = @(Get-DnsClientServerAddress -InterfaceIndex $adapter.ifIndex -ErrorAction Stop |
            ForEach-Object ServerAddresses)
        foreach ($expectedDns in @('1.1.1.1', '2606:4700:4700::1111')) {
            if ($expectedDns -notin $dns) { throw ('Required TUN DNS server is missing: ' + $expectedDns) }
        }
        # Exercise the configured system resolver, not an explicit alternate server.
        $null = Resolve-DnsName -Name example.com -DnsOnly -ErrorAction Stop
        if (-not (Plain-Https)) { throw 'A separate unproxied HTTPS request through the system route failed.' }
        $null = Service-Request @{ version = 1; operation = 'status' }
        $report.system_ipv4_candidate_passed = $true
        $report.ipv6_route_present = $true
        $report.ipv6_https_passed = Plain-Https 5 'https://[2606:4700:4700::1111]/cdn-cgi/trace'
        if ($RequireIpv6 -and -not $report.ipv6_https_passed) { throw 'Real IPv6 HTTPS did not pass; a route alone is insufficient.' }
        if ($TestCoreCrash) {
            $service = Get-CimInstance Win32_Service -Filter "Name='AriVPNSystemTunnel'"
            $core = @(Get-CimInstance Win32_Process -Filter "Name='xray.exe'" | Where-Object ParentProcessId -eq $service.ProcessId)
            if ($core.Count -ne 1) { throw 'Cannot identify exactly one service-owned core.' }
            Stop-Process -Id $core[0].ProcessId -Force -ErrorAction Stop
            Start-Sleep -Seconds 1
            $status = Service-Request @{ version = 1; operation = 'status' }
            if ($status.state -ne 'blocked' -or -not $status.guard -or (Plain-Https 3)) { throw 'Core crash did not remain fail closed.' }
            $report.core_crash_blocked = $true
        }
        $status = Service-Request @{ version = 1; operation = 'disconnect' }
        if ($status.state -ne 'idle' -or $status.guard) { throw 'Explicit disconnect did not release protection.' }
        $attempted = $false
        Start-Sleep -Seconds 1
        $report.routes_restored = (Routes-Snapshot) -eq $beforeRoutes
        $report.dns_restored = (Dns-Snapshot) -eq $beforeDns
        if (-not $report.routes_restored -or -not $report.dns_restored) { throw 'Network settings differ from the baseline; inspect the test host before accepting.' }
    }
} catch {
    $report.failure = $_.Exception.Message
    throw
} finally {
    if ($attempted) {
        try { $null = Service-Request @{ version = 1; operation = 'disconnect' } }
        catch { $report.recovery_required = 'Close AriVPN, stop the AriVPNSystemTunnel service as administrator, then run Program Files\AriVPN\AriVPNService.exe --recover-network as administrator.' }
    }
    $report | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $OutputDirectory 'acceptance.json') -Encoding utf8
}
