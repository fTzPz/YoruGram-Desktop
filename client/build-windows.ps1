param(
    [Parameter(Mandatory=$true)][string]$QtRoot,
    [string]$BuildDirectory = "$PSScriptRoot/out/windows",
    [string]$ServiceOrigin = ""
)
$ErrorActionPreference = 'Stop'
& cmake -S $PSScriptRoot -B $BuildDirectory -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$QtRoot" "-DARIVPN_SERVICE_ORIGIN=$ServiceOrigin"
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
