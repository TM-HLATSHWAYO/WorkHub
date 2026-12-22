# Run this script from any PowerShell directory:
#   powershell -ExecutionPolicy Bypass -File .\scripts\setup-windows.ps1
# Requires Visual Studio 2022 with the Desktop development with C++ workload.
[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release',
    [switch]$SkipTests
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Set-Location $root

function Assert-Command([string]$Name, [string]$InstallLink) {
    if (-not (Get-Command $Name -ErrorAction SilentlyContinue)) {
        throw "$Name is missing. Install it first: $InstallLink"
    }
}

Assert-Command 'git' 'https://git-scm.com/download/win'
Assert-Command 'cmake' 'https://cmake.org/download/'
Assert-Command 'ctest' 'https://cmake.org/download/'

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) {
    throw 'Visual Studio C++ Build Tools not found. Install Visual Studio 2022 with the Desktop development with C++ workload and Windows SDK.'
}
$vs = & $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) {
    throw 'Visual Studio 2022 MSVC x64 tools not found. Open Visual Studio Installer and add Desktop development with C++ (MSVC x64 and Windows SDK).'
}

$vcpkg = if ($env:VCPKG_ROOT) { Join-Path $env:VCPKG_ROOT 'vcpkg.exe' } else { 'C:\vcpkg\vcpkg.exe' }
if (-not (Test-Path $vcpkg)) {
    if ($env:VCPKG_ROOT) {
        throw "vcpkg was not found at $vcpkg. Bootstrap it in VCPKG_ROOT."
    }
    if (-not (Test-Path 'C:\vcpkg')) {
        Write-Host 'Cloning vcpkg into C:\vcpkg...'
        & git clone https://github.com/microsoft/vcpkg.git C:\vcpkg
        if ($LASTEXITCODE -ne 0) { throw 'vcpkg clone failed.' }
    }
    $bootstrap = 'C:\vcpkg\bootstrap-vcpkg.bat'
    if (-not (Test-Path $bootstrap)) {
        throw 'vcpkg bootstrap script missing. Check the C:\vcpkg installation.'
    }
    & $bootstrap
    if ($LASTEXITCODE -ne 0) { throw 'vcpkg bootstrap failed.' }
}
$vcpkgRoot = Split-Path -Parent $vcpkg
$toolchain = Join-Path $vcpkgRoot 'scripts\buildsystems\vcpkg.cmake'
if (-not (Test-Path $toolchain)) { throw "Cannot find vcpkg CMake toolchain: $toolchain" }

Write-Host 'Configuring WorkHub (vcpkg will install manifest dependencies if needed)...'
& cmake -S $root -B (Join-Path $root 'build') -G 'Visual Studio 17 2022' -A x64 "-DCMAKE_TOOLCHAIN_FILE=$toolchain" '-DVCPKG_TARGET_TRIPLET=x64-windows'
if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed.' }

Write-Host 'Building WorkHub...'
& cmake --build (Join-Path $root 'build') --config $Configuration
if ($LASTEXITCODE -ne 0) { throw 'WorkHub build failed.' }

if (-not $SkipTests) {
    Write-Host 'Running available tests...'
    & ctest --test-dir (Join-Path $root 'build') -C $Configuration --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw 'WorkHub tests failed.' }
}
Write-Host ''
Write-Host 'Build completed. To start the app (from the repository root), run:'
Write-Host ".\build\$Configuration\workhub.exe"
Write-Host 'The local site is http://127.0.0.1:18080/'
Write-Host 'WorkHub creates ./data/workhub.db automatically on startup; PostgreSQL is not required.'
