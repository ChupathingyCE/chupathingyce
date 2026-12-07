param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",
    [string]$Sdl3Root = ""
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot

. (Join-Path $PSScriptRoot "with_uwp_msvc.ps1")

$llvmCandidates = @(
    $(if ($env:RUNNER_TEMP) { Join-Path $env:RUNNER_TEMP "llvm\bin" }),
    (Join-Path $repoRoot "build\uwp-xb1-deps\llvm\bin")
)
foreach ($cand in $llvmCandidates) {
    if ($cand -and (Test-Path (Join-Path $cand "clang.exe"))) {
        $env:PATH = "$cand;$env:PATH"
        break
    }
}

if (-not $Sdl3Root) {
    $Sdl3Root = Join-Path $repoRoot "build\uwp-xb1-deps\SDL3-uwp"
}
if (-not (Test-Path (Join-Path $Sdl3Root "include\SDL3\SDL.h"))) {
    throw "SDL3-uwp not found at $Sdl3Root. Run tools\setup_uwp_xb1.ps1 first."
}
$env:HALO_UWP_SDL3_ROOT = (Resolve-Path $Sdl3Root).Path

Write-Host "Toolchain:"
& clang --version | Select-Object -First 1
& lld-link --version | Select-Object -First 1
& cl.exe 2>&1 | Select-Object -First 1
& ninja --version

Push-Location $repoRoot
try {
    $configureArgs = @(
        "configure.py",
        "--portable",
        "--pgo=off",
        "--lto=thin",
        "--without-ffmpeg",
        "--without-ragdolls"
    )
    if ($Configuration -eq "Release") {
        $configureArgs += "--release"
    }

    Write-Host "Running configure.py ($($configureArgs -join ' '))..."
    & python @configureArgs
    if ($LASTEXITCODE -ne 0) { throw "configure.py failed with exit code $LASTEXITCODE" }

    Write-Host "Patching bgfx embedded clear shaders to SM 4.0 (D3D11 FL 10_1)..."
    & python tools\patch_bgfx_uwp_sm4.py
    if ($LASTEXITCODE -ne 0) { throw "patch_bgfx_uwp_sm4.py failed with exit code $LASTEXITCODE" }

    Write-Host "Building full ChupathingyCE Xbox One UWP D3D11 engine (ninja uwp64)..."
    & ninja -k 0 uwp64
    if ($LASTEXITCODE -ne 0) { throw "ninja uwp64 failed with exit code $LASTEXITCODE" }
} finally {
    Pop-Location
}

Write-Host "Full engine build completed: build\uwp64\chupathingyce_xb1.exe"
