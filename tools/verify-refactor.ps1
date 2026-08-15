param(
    [string]$BuildDirectory = "build-refactor",
    [switch]$SkipConfigure
)

$ErrorActionPreference = "Stop"

function Find-CMake {
    $pathCommand = Get-Command cmake -CommandType Application -ErrorAction SilentlyContinue
    if ($pathCommand) {
        return $pathCommand.Source
    }

    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path -LiteralPath $vswhere) {
        $buildToolsPath = & $vswhere -latest -products * `
            -requires Microsoft.Component.MSBuild -property installationPath
        if ($LASTEXITCODE -eq 0 -and -not [string]::IsNullOrWhiteSpace($buildToolsPath)) {
            $bundledCmake = Join-Path $buildToolsPath `
                "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
            if (Test-Path -LiteralPath $bundledCmake) {
                return $bundledCmake
            }
        }
    }

    throw "CMake was not found on PATH or in Visual Studio Build Tools."
}

$cmake = Find-CMake

function Invoke-Checked {
    param(
        [Parameter(Mandatory = $true)]
        [string]$Description,

        [Parameter(Mandatory = $true)]
        [scriptblock]$Command
    )

    Write-Host "==> $Description"
    & $Command
    if ($LASTEXITCODE -ne 0) {
        exit $LASTEXITCODE
    }
}

if ([string]::IsNullOrWhiteSpace($BuildDirectory)) {
    throw "BuildDirectory must not be empty."
}

$repositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$gitSafeRoot = $repositoryRoot.Replace('\', '/')
Push-Location $repositoryRoot
try {
    if (-not $SkipConfigure) {
        Invoke-Checked "Configure Release x64 build" {
            & $cmake -S . -B $BuildDirectory -G "Visual Studio 17 2022" -A x64
        }
    }

    Invoke-Checked "Build Release x64 executable" {
        & $cmake --build $BuildDirectory --config Release
    }

    Invoke-Checked "Check patch whitespace" {
        git -c "safe.directory=$gitSafeRoot" diff --check
    }
}
finally {
    Pop-Location
}
