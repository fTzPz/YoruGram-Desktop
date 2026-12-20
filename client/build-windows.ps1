param(
    [Parameter(Mandatory=$true)][string]$QtRoot,
    [string]$BuildDirectory = "$PSScriptRoot/out/windows",
    [string]$ServiceOrigin = "",
    [switch]$ExperimentalSystemTunnel,
    [string]$InnoSetupCompiler = ""
)
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$QtRoot = (Resolve-Path -LiteralPath $QtRoot).Path
$qtBin = Join-Path $QtRoot 'bin'
if (!(Test-Path -LiteralPath (Join-Path $qtBin 'windeployqt.exe'))) { throw 'Expected a Windows Qt kit.' }
& git -C $repoRoot diff --quiet
if ($LASTEXITCODE -ne 0) { throw 'Commit tracked source changes before building.' }
& git -C $repoRoot diff --cached --quiet
if ($LASTEXITCODE -ne 0) { throw 'Commit staged source changes before building.' }
$commit = (& git -C $repoRoot rev-parse HEAD)
if ($LASTEXITCODE -ne 0 -or $commit -notmatch '^[a-f0-9]{40}$tunFlag = if ($ExperimentalSystemTunnel) { 'ON' } else { 'OFF' }
& cmake -S $PSScriptRoot -B $BuildDirectory -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$QtRoot" "-DARIVPN_SERVICE_ORIGIN=$ServiceOrigin" "-DARIVPN_EXPERIMENTAL_SYSTEM_TUN=$tunFlag" "-DBUILD_TESTING=ON"
if ($LASTEXITCODE -ne 0) { throw 'Configure failed.' }
& cmake --build $BuildDirectory --config Release --parallel 2
if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
& ctest --test-dir $BuildDirectory -C Release --output-on-failure --no-tests=error
if ($LASTEXITCODE -ne 0) { throw 'Client checks failed.' }
& cmake --install $BuildDirectory --config Release --prefix $dist
if ($LASTEXITCODE -ne 0) { throw 'Install staging failed.' }
& (Join-Path $QtRoot 'bin/windeployqt.exe') --release --compiler-runtime (Join-Path $dist 'AriVPN.exe')
if ($LASTEXITCODE -ne 0) { throw 'Qt runtime staging failed.' }
& python (Join-Path $PSScriptRoot 'fetch_xray.py') --platform windows-x64 --output (Join-Path $dist 'core/xray.exe')
if ($LASTEXITCODE -ne 0) { throw 'Pinned core download failed.' }
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '../LICENSE') -Destination (Join-Path $dist 'LICENSE')
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'THIRD_PARTY_NOTICES.md') -Destination $dist
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'licenses') -Destination $dist -Recurse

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
) { throw 'Cannot identify source revision.' }
$dist = Join-Path $PSScriptRoot 'dist'
if (Test-Path -LiteralPath $dist) { throw 'Choose a fresh dist directory before packaging.' }
$oldPath = $env:PATH
try {
$env:PATH = "$qtBin;$oldPath"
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

# Record checksums only after packaging and all configured checks have completed.
& git -C $repoRoot diff --quiet
if ($LASTEXITCODE -ne 0) { throw 'Tracked source changed during build.' }
& git -C $repoRoot diff --cached --quiet
if ($LASTEXITCODE -ne 0) { throw 'Staged source changed during build.' }
$currentCommit = (& git -C $repoRoot rev-parse HEAD)
if ($LASTEXITCODE -ne 0 -or $currentCommit -ne $commit) { throw 'Source revision changed during build.' }
$mode = if ($ExperimentalSystemTunnel) { 'system-test' } else { 'proxy' }
$artifactRoot = Join-Path $PSScriptRoot 'artifacts'
New-Item -ItemType Directory -Force -Path $artifactRoot | Out-Null
$stem = "AriVPN-Windows-x64-$mode-$commit"
$sourceZip = Join-Path $artifactRoot "$stem-source.zip"
$report = Join-Path $artifactRoot "$stem-manifest.json"
if ((Test-Path -LiteralPath $sourceZip) -or (Test-Path -LiteralPath $report)) { throw 'Preserve or move existing evidence before retrying.' }
& git -C $repoRoot archive --format=zip "--output=$sourceZip" $commit client LICENSE
if ($LASTEXITCODE -ne 0) { throw 'Source archive failed.' }
$files = @(Get-ChildItem -LiteralPath $dist -File -Recurse | Sort-Object FullName | ForEach-Object {
    @{ file = ('dist/' + $_.FullName.Substring($dist.Length + 1).Replace('\','/')); bytes = $_.Length; sha256 = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant() }
})
$files += @{ file = ('artifacts/' + (Split-Path -Leaf $sourceZip)); bytes = (Get-Item -LiteralPath $sourceZip).Length; sha256 = (Get-FileHash -LiteralPath $sourceZip -Algorithm SHA256).Hash.ToLowerInvariant() }
if ($InnoSetupCompiler) {
    $installerName = if ($ExperimentalSystemTunnel) { 'AriVPN-System-Test-Setup-x64.exe' } else { 'AriVPN-Setup-x64.exe' }
    $installer = Join-Path $artifactRoot $installerName
    $files += @{ file = ('artifacts/' + $installerName); bytes = (Get-Item -LiteralPath $installer).Length; sha256 = (Get-FileHash -LiteralPath $installer -Algorithm SHA256).Hash.ToLowerInvariant() }
}
@{ product = 'AriVPN'; platform = 'windows-x64'; mode = $mode; project_commit = $commit; ctest_passed = $true; signing_verified = $false; physical_device_tested = $false; files = $files } | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $report -Encoding UTF8
Write-Host "Candidate staged; manifest: $report. Signing and native data-path acceptance are still required."
} finally {
    $env:PATH = $oldPath
}
