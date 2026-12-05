param(
    [string]$DepsRoot = "build\uwp-xb1-deps"
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
$depsDir = if ([System.IO.Path]::IsPathRooted($DepsRoot)) { $DepsRoot } else { Join-Path $repoRoot $DepsRoot }
New-Item -ItemType Directory -Force -Path $depsDir | Out-Null

# 1. Fetch pinned XboxEmulationHub/SDL3-uwp release-uwp-3.4.20 prebuilt x64 WindowsStore package
$sdlRoot = Join-Path $depsDir "SDL3-uwp"
$sdlHeader = Join-Path $sdlRoot "include\SDL3\SDL.h"
if (-not (Test-Path $sdlHeader)) {
    $sdlUrl = "https://github.com/XboxEmulationHub/SDL3-uwp/releases/download/release-uwp-3.4.20/SDL-UWP.zip"
    $sdlSha = "9D34D50EA8D30226C5E0BA0AA2B525390A59ACCD04207470778FAFB8E9844EC8"
    $zipPath = Join-Path $depsDir "SDL-UWP.zip"
    Write-Host "Downloading SDL3-uwp (release-uwp-3.4.20)..."
    Invoke-WebRequest -Uri $sdlUrl -OutFile $zipPath
    $actual = (Get-FileHash -Path $zipPath -Algorithm SHA256).Hash
    if ($actual -ne $sdlSha) {
        Remove-Item -Force $zipPath
        throw "SDL-UWP.zip SHA-256 mismatch: expected $sdlSha, got $actual"
    }
    $extractTmp = Join-Path $depsDir "sdl3-extract"
    if (Test-Path $extractTmp) { Remove-Item -Recurse -Force $extractTmp }
    Expand-Archive -Path $zipPath -DestinationPath $extractTmp -Force
    Remove-Item -Force $zipPath

    $foundHeader = Get-ChildItem -Path $extractTmp -Recurse -Filter "SDL.h" | Where-Object {
        $_.Directory.Name -eq "SDL3"
    } | Select-Object -First 1
    if (-not $foundHeader) {
        throw "SDL3/SDL.h not found in extracted SDL-UWP.zip"
    }
    $resolvedRoot = Split-Path -Parent (Split-Path -Parent $foundHeader.Directory.FullName)
    if (Test-Path $sdlRoot) { Remove-Item -Recurse -Force $sdlRoot }
    Move-Item -Path $resolvedRoot -Destination $sdlRoot
    if (Test-Path $extractTmp) { Remove-Item -Recurse -Force $extractTmp }
    Write-Host "SDL3-uwp installed to $sdlRoot"
} else {
    Write-Host "SDL3-uwp already present at $sdlRoot"
}

# 2. Ensure Clang 22.1.8 is installed (windows-2025's default Clang 20 fails STL1000 against VS 18 headers)
$llvmDir = if ($env:RUNNER_TEMP) { Join-Path $env:RUNNER_TEMP "llvm" } else { Join-Path $depsDir "llvm" }
$clangBin = Join-Path $llvmDir "bin\clang.exe"
$needLlvm = $true
if (Test-Path $clangBin) {
    $ver = & $clangBin --version | Select-Object -First 1
    if ($ver -match "clang version 22\.") {
        $needLlvm = $false
        Write-Host "Using cached Clang 22: $ver"
    }
} elseif (Get-Command "clang.exe" -ErrorAction SilentlyContinue) {
    $ver = & clang.exe --version | Select-Object -First 1
    if ($ver -match "clang version 22\.") {
        $needLlvm = $false
        Write-Host "Using system Clang 22: $ver"
    }
}

if ($needLlvm) {
    $ProgressPreference = "SilentlyContinue"
    $llvmUrl = "https://github.com/llvm/llvm-project/releases/download/llvmorg-22.1.8/LLVM-22.1.8-win64.exe"
    $llvmSha = "16E5709785FEF73C854646241C4A92C5CD574318D1B33C63330DD7721903E55C"
    $installer = Join-Path $depsDir "LLVM-22.1.8-win64.exe"
    Write-Host "Downloading LLVM 22.1.8 for Windows..."
    Invoke-WebRequest -Uri $llvmUrl -OutFile $installer
    $actual = (Get-FileHash -Path $installer -Algorithm SHA256).Hash
    if ($actual -ne $llvmSha) {
        Remove-Item -Force $installer
        throw "LLVM-22.1.8-win64.exe SHA-256 mismatch: expected $llvmSha, got $actual"
    }
    Write-Host "Installing LLVM 22.1.8 to $llvmDir..."
    Start-Process -Wait -FilePath $installer -ArgumentList "/S", "/D=$llvmDir"
    Remove-Item -Force $installer
    if (-not (Test-Path $clangBin)) {
        throw "LLVM 22.1.8 installation failed: $clangBin missing"
    }
    & $clangBin --version
}

if (Test-Path (Join-Path $llvmDir "bin")) {
    $env:PATH = "$(Join-Path $llvmDir 'bin');$env:PATH"
    if ($env:GITHUB_PATH) {
        Join-Path $llvmDir "bin" | Out-File -Append -Encoding utf8 $env:GITHUB_PATH
    }
}
