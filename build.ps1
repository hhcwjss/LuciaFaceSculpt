<#
.SYNOPSIS
    Build and package LuciaFaceSculpt.dll (standalone VODKA mod for GTA VI 1.0.2.1).
.DESCRIPTION
    Compiles vendored MinHook + src/lucia_face_sculpt.cpp using MinGW-w64 (x86_64-w64-mingw32-g++/gcc),
    strips symbols, and creates a release archive in dist/.
.PARAMETER Version
    Release version tag used for the output ZIP filename (default: v1.0.0).
.PARAMETER MinGwBin
    Optional path to MinGW-w64 bin directory. Auto-detects PATH or local w64devkit if omitted.
#>
param(
    [string]$Version = "v1.4.0",
    [string]$MinGwBin = ""
)

$ErrorActionPreference = "Stop"
$Root = $PSScriptRoot

function Find-Tool([string[]]$Names) {
    $searchDirs = @()
    if ($MinGwBin) { $searchDirs += $MinGwBin }
    $searchDirs += @(
        "C:\msys64\mingw64\bin",
        "C:\mingw64\bin",
        "C:\ProgramData\mingw64\mingw64\bin",
        "E:\GAME\GTA6\tools\w64devkit\w64devkit\bin"
    )
    foreach ($n in $Names) {
        if ($MinGwBin -and (Test-Path (Join-Path $MinGwBin $n))) {
            return (Join-Path $MinGwBin $n)
        }
        $cmd = Get-Command $n -ErrorAction SilentlyContinue
        if ($cmd) { return $cmd.Source }
    }
    foreach ($d in $searchDirs) {
        foreach ($n in $Names) {
            $p = Join-Path $d $n
            if (Test-Path $p) { return $p }
        }
    }
    throw "Could not find $($Names -join ' / '). Install MinGW-w64 or pass -MinGwBin <path>."
}

$gcc   = Find-Tool @("x86_64-w64-mingw32-gcc.exe", "gcc.exe")
$gxx   = Find-Tool @("x86_64-w64-mingw32-g++.exe", "g++.exe")
$strip = Find-Tool @("strip.exe")

$BuildDir = Join-Path $Root "build"
$DistDir  = Join-Path $Root "dist"
New-Item -ItemType Directory -Force $BuildDir, $DistDir | Out-Null

$MhInc = Join-Path $Root "third_party\minhook\include"
$MhSrc = Join-Path $Root "third_party\minhook\src"
$MhFiles = @(
    (Join-Path $MhSrc "buffer.c"),
    (Join-Path $MhSrc "hook.c"),
    (Join-Path $MhSrc "trampoline.c"),
    (Join-Path $MhSrc "hde\hde64.c")
)

$MhObjs = @()
Write-Host "[1/3] Compiling MinHook..." -ForegroundColor Cyan
foreach ($f in $MhFiles) {
    $obj = Join-Path $BuildDir ("mh_" + [IO.Path]::GetFileNameWithoutExtension($f) + ".o")
    & $gcc -O2 -I $MhInc -c $f -o $obj
    if ($LASTEXITCODE -ne 0) { throw "Failed compiling $f" }
    $MhObjs += $obj
}

$OutDll = Join-Path $DistDir "LuciaFaceSculpt.dll"
Write-Host "[2/3] Compiling LuciaFaceSculpt.dll..." -ForegroundColor Cyan
& $gxx -shared -O2 -std=c++20 -static -static-libgcc -static-libstdc++ "-Wl,--kill-at" `
    -I $MhInc `
    (Join-Path $Root "src\lucia_face_sculpt.cpp") `
    (Join-Path $Root "src\mirror_unlock.cpp") `
    (Join-Path $Root "src\d3d12_tex_swap.cpp") `
    $MhObjs `
    -o $OutDll -lgdi32 -luser32 -lwinmm -lole32
if ($LASTEXITCODE -ne 0) { throw "Failed compiling LuciaFaceSculpt.dll" }

& $strip --strip-unneeded $OutDll

Write-Host "[3/3] Packaging release ZIP..." -ForegroundColor Cyan
$Stage = Join-Path $BuildDir "stage"
if (Test-Path $Stage) { Remove-Item -Recurse -Force $Stage }
New-Item -ItemType Directory -Force $Stage | Out-Null

Copy-Item $OutDll $Stage
if (Test-Path (Join-Path $Root "assets")) {
    $DataStage = Join-Path $Stage "LuciaFaceSculpt"
    New-Item -ItemType Directory -Force $DataStage | Out-Null
    Copy-Item (Join-Path $Root "assets\*") $DataStage -Recurse -Force
}
Copy-Item (Join-Path $Root "README.md") $Stage
Copy-Item (Join-Path $Root "README.zh-CN.md") $Stage
Copy-Item (Join-Path $Root "LICENSE") $Stage

$ZipPath = Join-Path $DistDir "LuciaFaceSculpt-$Version.zip"
if (Test-Path $ZipPath) { Remove-Item -Force $ZipPath }
Compress-Archive -Path "$Stage\*" -DestinationPath $ZipPath -CompressionLevel Optimal

$dllInfo = Get-Item $OutDll
$zipInfo = Get-Item $ZipPath
Write-Host "Done!" -ForegroundColor Green
Write-Host "  DLL: $($dllInfo.FullName) ($($dllInfo.Length) bytes)"
Write-Host "  ZIP: $($zipInfo.FullName) ($($zipInfo.Length) bytes)"
