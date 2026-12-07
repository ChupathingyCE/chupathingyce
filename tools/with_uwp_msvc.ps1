param(
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$Command
)

$ErrorActionPreference = "Stop"

function Ensure-ToolOnPath {
    param(
        [string]$ToolName,
        [string[]]$CandidateDirs
    )

    if (Get-Command $ToolName -ErrorAction SilentlyContinue) {
        return
    }

    foreach ($dir in $CandidateDirs) {
        if ($dir -and (Test-Path (Join-Path $dir $ToolName))) {
            $env:PATH = "$dir;$env:PATH"
            return
        }
    }
}

function Enter-UwpMsvcEnvironment {
    $vsInstallerDir = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer"
    Ensure-ToolOnPath -ToolName "vswhere.exe" -CandidateDirs @($vsInstallerDir)

    $vswhere = Get-Command "vswhere.exe" -ErrorAction SilentlyContinue
    if (-not $vswhere) {
        throw "vswhere.exe not found in PATH or $vsInstallerDir"
    }

    $installPath = & $vswhere.Source -latest -products * `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
        -property installationPath | Select-Object -First 1

    if (-not $installPath) {
        throw "No Visual Studio installation with x64 C++ tools found via vswhere."
    }

    if (-not ($env:VSCMD_ARG_TGT_ARCH -eq "x64" -and $env:VSCMD_ARG_app_platform -eq "UWP" -and $env:LIB -match "\\store")) {
        $vcvars = Join-Path $installPath "VC\Auxiliary\Build\vcvarsall.bat"
        if (-not (Test-Path $vcvars)) {
            throw "vcvarsall.bat not found at $vcvars"
        }

        Write-Host "Loading MSVC x64 UWP environment from $installPath..."
        $envLines = cmd.exe /d /s /c "`"$vcvars`" x64 uwp && set"
        if ($LASTEXITCODE -ne 0) {
            throw "vcvarsall.bat x64 uwp failed with exit code $LASTEXITCODE"
        }

        foreach ($line in $envLines) {
            $eq = $line.IndexOf('=')
            if ($eq -gt 0) {
                $name = $line.Substring(0, $eq)
                $value = $line.Substring($eq + 1)
                [System.Environment]::SetEnvironmentVariable($name, $value, "Process")
            }
        }
    }

    if (-not ($env:LIB -match "\\store")) {
        throw "UWP Store library path (x64\store) missing from LIB after vcvarsall.bat x64 uwp. LIB=$env:LIB"
    }

    $vsCmakeBase = Join-Path $installPath "Common7\IDE\CommonExtensions\Microsoft\CMake"
    Ensure-ToolOnPath -ToolName "cmake.exe" -CandidateDirs @(
        (Join-Path $vsCmakeBase "CMake\bin")
    )
    Ensure-ToolOnPath -ToolName "ninja.exe" -CandidateDirs @(
        (Join-Path $vsCmakeBase "Ninja"),
        (Join-Path $env:RUNNER_TEMP "tools")
    )

    if (-not (Get-Command "ninja.exe" -ErrorAction SilentlyContinue)) {
        $toolsDir = if ($env:RUNNER_TEMP) { Join-Path $env:RUNNER_TEMP "tools" } else { Join-Path $env:TEMP "uwp-xb1-tools" }
        New-Item -ItemType Directory -Force -Path $toolsDir | Out-Null
        $ninjaZip = Join-Path $toolsDir "ninja-win.zip"
        Write-Host "Downloading Ninja to $toolsDir..."
        Invoke-WebRequest -Uri "https://github.com/ninja-build/ninja/releases/download/v1.12.1/ninja-win.zip" -OutFile $ninjaZip
        Expand-Archive -Path $ninjaZip -DestinationPath $toolsDir -Force
        Remove-Item -Force $ninjaZip
        $env:PATH = "$toolsDir;$env:PATH"
    }
}

Enter-UwpMsvcEnvironment

if ($Command -and $Command.Count -gt 0) {
    $exe = $Command[0]
    $argsList = if ($Command.Count -gt 1) { $Command[1..($Command.Count - 1)] } else { @() }
    & $exe @argsList
    exit $LASTEXITCODE
}
