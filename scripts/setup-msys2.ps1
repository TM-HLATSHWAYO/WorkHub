# WorkHub build using the existing MSYS2 UCRT64 compiler.
# In PowerShell: powershell -ExecutionPolicy Bypass -File .\scripts\setup-msys2.ps1
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$ucrt = 'C:\msys64\ucrt64\bin'
if (-not (Test-Path (Join-Path $ucrt 'g++.exe'))) {
    throw 'MSYS2 UCRT64 GCC missing. Install it using the MSYS2 UCRT64 terminal.'
}
$env:PATH = "$ucrt;$env:PATH"
foreach ($tool in @('g++', 'cmake', 'ninja', 'pkg-config')) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
        throw "Missing $tool. Install its MSYS2 UCRT64 package using pacman."
    }
}
$required = @('asio', 'sqlite3', 'libsodium', 'curl', 'openssl')
# Determine missing packages from the UCRT64 pacman package registry, not from PATH alone.
$pacman = 'C:\msys64\usr\bin\pacman.exe'
if (-not (Test-Path $pacman)) { throw 'MSYS2 pacman is missing.' }
$packages = @(
    'mingw-w64-ucrt-x86_64-asio',
    'mingw-w64-ucrt-x86_64-sqlite3',
    'mingw-w64-ucrt-x86_64-libsodium',
    'mingw-w64-ucrt-x86_64-curl',
    'mingw-w64-ucrt-x86_64-openssl',
    'mingw-w64-ucrt-x86_64-pkgconf'
)
foreach ($package in $packages) {
    & $pacman -Q $package *> $null
    if ($LASTEXITCODE -ne 0) {
        throw "Missing package: $package. Open the MSYS2 UCRT64 terminal and run: pacman -S --needed $($packages -join ' ')"
    }
}
Set-Location $root
Write-Host 'Configuring WorkHub with MSYS2 UCRT64 GCC and Ninja...'
& cmake -S . -B build-msys2 -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe" "-DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe" "-DCMAKE_PREFIX_PATH=C:/msys64/ucrt64" "-DCMAKE_MAKE_PROGRAM=C:/msys64/ucrt64/bin/ninja.exe"
if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed.' }
& cmake --build build-msys2
if ($LASTEXITCODE -ne 0) { throw 'Compilation failed.' }
& ctest --test-dir build-msys2 --output-on-failure
if ($LASTEXITCODE -ne 0) { throw 'Tests failed.' }
Write-Host 'Build finished. From the WorkHub folder run: .\build-msys2\workhub.exe'
