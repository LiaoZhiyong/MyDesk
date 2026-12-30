# Build Release and package dist\ into the fixed-name GitHub Release asset
# MyDesk-windows-x64.zip (consumed by the in-app online updater).
param(
    [string]$QtBin = "D:\Qt\5.15.2\msvc2019_64\bin",
    [switch]$SkipBuild,
    [switch]$SkipDist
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

# Package in a staging directory so we never have to overwrite a running dist\MyDesk.exe,
# and drop ANGLE OpenGL libraries that the QWidget raster renderer never loads.
$stage = Join-Path $buildDir 'release-stage'
if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
New-Item -ItemType Directory -Path $stage -Force | Out-Null
try {
    Copy-Item -Path (Join-Path $dist '*') -Destination $stage -Recurse -Force
    Copy-Item -LiteralPath $exeOut -Destination (Join-Path $stage 'MyDesk.exe') -Force
    foreach ($angleLib in @('libEGL.dll', 'libGLESv2.dll')) {
        $p = Join-Path $stage $angleLib
        if (Test-Path -LiteralPath $p) { Remove-Item -LiteralPath $p -Force }
    }

    if (-not $SkipDist) {
        # Keep the local dist folder in sync when it is not currently running.
        try { Copy-Item -LiteralPath $exeOut -Destination (Join-Path $dist 'MyDesk.exe') -Force } catch {}
    }

    $assetDir = Join-Path $buildDir 'release-assets'
    New-Item -ItemType Directory -Path $assetDir -Force | Out-Null
    $zipPath = Join-Path $assetDir 'MyDesk-windows-x64.zip'
    if (Test-Path -LiteralPath $zipPath) { Remove-Item -LiteralPath $zipPath -Force }
    Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zipPath -CompressionLevel Optimal

    # Small exe-only package preferred by the online updater when Qt DLLs are unchanged.
    $exeZipPath = Join-Path $assetDir 'MyDesk-exe.zip'
    if (Test-Path -LiteralPath $exeZipPath) { Remove-Item -LiteralPath $exeZipPath -Force }
    Compress-Archive -Path (Join-Path $stage 'MyDesk.exe') -DestinationPath $exeZipPath -CompressionLevel Optimal

    foreach ($p in @($zipPath, $exeZipPath)) {
        $hash = (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant()
        $size = (Get-Item -LiteralPath $p).Length
        Write-Output "Package: $p"
        Write-Output "Size:    $size bytes"
        Write-Output "SHA256:  $hash"
    }
} finally {
    if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue }
}
