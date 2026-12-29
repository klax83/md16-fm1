<#
.SYNOPSIS
    Build a flashable MD16.fwsc firmware image using m-vave/fm1_open + JieLi PI32v2 2.5.3.
.EXAMPLE
    .\tools\build_fwsc.ps1 -Toolchain 'C:\JL\pi32'
#>
param(
    [string]$Toolchain = $env:FM1_PI32_TOOLCHAIN,
    [string]$Fm1OpenDir = (Join-Path (Split-Path $PSScriptRoot -Parent) "..\fm1_open")
)

$ErrorActionPreference = "Stop"
if (-not $Toolchain) { $Toolchain = "C:\JL\pi32" }
if (-not (Test-Path (Join-Path $Toolchain "bin\clang.exe"))) {
    throw "JieLi PI32v2 2.5.3 toolchain not found at $Toolchain. Install from https://jl-update.oss-cn-shenzhen.aliyuncs.com/2.5.3.exe"
}

$Md16Dir = Split-Path $PSScriptRoot -Parent
$DestOverlay = Join-Path $Fm1OpenDir "app\md16"
New-Item -ItemType Directory -Force -Path $DestOverlay | Out-Null

Write-Host "[MD-16] Staging portable C11 firmware into $DestOverlay ..."
foreach ($sub in @("hal", "dsp", "seq", "ui", "storage")) {
    Copy-Item -Recurse -Force (Join-Path $Md16Dir $sub) (Join-Path $DestOverlay $sub)
}
Copy-Item -Force (Join-Path $Md16Dir "app_main.h") $DestOverlay
Copy-Item -Force (Join-Path $Md16Dir "app_main.c") $DestOverlay

Write-Host "[MD-16] Invoking fm1_open SDK FirmwareOnly build..."
Push-Location $Fm1OpenDir
try {
    & ".\sdk\Build.ps1" -FirmwareOnly -Toolchain $Toolchain
} finally {
    Pop-Location
}
Write-Host "[MD-16] Done! Check $Fm1OpenDir\build\dx7\generated\ for the output .fwsc image."
