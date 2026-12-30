# Build Release and package dist\ into the fixed-name GitHub Release asset
# MyDesk-windows-x64.zip (consumed by the in-app online updater).
param(
    [string]$QtBin = "D:\Qt\5.15.2\msvc2019_64\bin",
    [switch]$SkipBuild
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$dist = Join-Path $root 'dist'
$buildDir = Join-Path $root 'build'

if (-not $SkipBuild) {
    cmake --build $buildDir --config Release -- -p:TrackFileAccess=false
}

$exeOut = Join-Path $buildDir 'Release\MyDesk.exe'
if (-not (Test-Path -LiteralPath $exeOut)) { throw "Missing Release binary: $exeOut" }
Copy-Item -LiteralPath $exeOut -Destination (Join-Path $dist 'MyDesk.exe') -Force

# Online updater uses native WinHTTP; keep using the unpatched Qt DLLs already in dist\.
$assetDir = Join-Path $buildDir 'release-assets'
New-Item -ItemType Directory -Path $assetDir -Force | Out-Null
$zipPath = Join-Path $assetDir 'MyDesk-windows-x64.zip'
if (Test-Path -LiteralPath $zipPath) { Remove-Item -LiteralPath $zipPath -Force }
Compress-Archive -Path (Join-Path $dist '*') -DestinationPath $zipPath -CompressionLevel Optimal

$hash = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
$size = (Get-Item -LiteralPath $zipPath).Length
Write-Output "Package: $zipPath"
Write-Output "Size:    $size bytes"
Write-Output "SHA256:  $hash"
