param(
    [Parameter(Mandatory=$true)][string]$QtRoot,
    [string]$BuildDirectory = "$PSScriptRoot/out/windows",
    [string]$ServiceOrigin = "",
    [switch]$ExperimentalSystemTunnel,
    [string]$InnoSetupCompiler = ""
)
$ErrorActionPreference = 'Stop'
$tunFlag = if ($ExperimentalSystemTunnel) { 'ON' } else { 'OFF' }
& cmake -S $PSScriptRoot -B $BuildDirectory -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$QtRoot" "-DARIVPN_SERVICE_ORIGIN=$ServiceOrigin" "-DARIVPN_EXPERIMENTAL_SYSTEM_TUN=$tunFlag"
if ($LASTEXITCODE -ne 0) { throw 'Configure failed.' }
& cmake --build $BuildDirectory --config Release --parallel 2
if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
& ctest --test-dir $BuildDirectory -C Release --output-on-failure
if ($LASTEXITCODE -ne 0) { throw 'Client checks failed.' }
$dist = Join-Path $PSScriptRoot 'dist'
if (Test-Path -LiteralPath $dist) { throw 'Choose a fresh dist directory before packaging.' }
& cmake --install $BuildDirectory --config Release --prefix $dist
if ($LASTEXITCODE -ne 0) { throw 'Install staging failed.' }
& (Join-Path $QtRoot 'bin/windeployqt.exe') --release --compiler-runtime (Join-Path $dist 'AriVPN.exe')
if ($LASTEXITCODE -ne 0) { throw 'Qt runtime staging failed.' }
& python (Join-Path $PSScriptRoot 'fetch_xray.py') --platform windows-x64 --output (Join-Path $dist 'core/xray.exe')
if ($LASTEXITCODE -ne 0) { throw 'Pinned core download failed.' }
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '../LICENSE') -Destination (Join-Path $dist 'LICENSE')
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'THIRD_PARTY_NOTICES.md') -Destination $dist
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'licenses') -Destination $dist -Recurse
Write-Host 'Staged AriVPN in dist. Verify the Windows data path and sign the release before distribution.'

if ($ExperimentalSystemTunnel) {
    & python (Join-Path $PSScriptRoot 'fetch_wintun.py') --output (Join-Path $dist 'core/wintun.dll')
    if ($LASTEXITCODE -ne 0) { throw 'Pinned Wintun download failed.' }
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Install-System-Service.ps1') -Destination $dist
}
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'tests/acceptance-windows.ps1') -Destination $dist
$testRoot = if (Test-Path (Join-Path $BuildDirectory 'Release/AriVPN.exe')) { Join-Path $BuildDirectory 'Release' } else { $BuildDirectory }
foreach ($test in @('arivpn_client_test.exe', 'arivpn_pairing_test.exe', 'arivpn_service_protocol_test.exe', 'arivpn_service_recovery_test.exe', 'arivpn_service_probe_epoch_test.exe', 'arivpn_cloud_test.exe')) {
    Copy-Item -LiteralPath (Join-Path $testRoot $test) -Destination $dist
}
if ($InnoSetupCompiler) {
    $recipe = if ($ExperimentalSystemTunnel) { 'AriVPN.Service.iss' } else { 'AriVPN.iss' }
    & $InnoSetupCompiler (Join-Path $PSScriptRoot $recipe)
    if ($LASTEXITCODE -ne 0) { throw 'Installer compilation failed.' }
}
