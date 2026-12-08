# Builds Nitro Fan Control with the Visual Studio Build Tools' bundled CMake + Ninja.
# Usage: powershell -ExecutionPolicy Bypass -File Build.ps1 [-Config Release|Debug]
param([string]$Config = "Release")
$ErrorActionPreference = "Stop"

$VsWhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$VsPath = & $VsWhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $VsPath) { throw "Visual Studio Build Tools with the C++ workload were not found." }

$CMake = "$VsPath\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
$Ninja = "$VsPath\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
$BuildDir = Join-Path $PSScriptRoot "Build\$Config"

# Import the x64 developer environment (cl, link, rc, Windows SDK paths) into this session.
$DevShellVars = cmd /c "`"$VsPath\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>nul && set"
foreach ($Line in $DevShellVars) {
    if ($Line -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2]) }
}

& $CMake -S $PSScriptRoot -B $BuildDir -G Ninja "-DCMAKE_MAKE_PROGRAM=$Ninja" "-DCMAKE_BUILD_TYPE=$Config"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $CMake --build $BuildDir
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Write-Host "Built: $BuildDir\NitroFanControl.exe"
