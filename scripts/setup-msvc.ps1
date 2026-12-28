# Set the environment of the MSVC compiler for the next steps of a GitHub Actions job,
# as in a Visual Studio Developer Prompt.
#
# Usage: setup-msvc.ps1 [architecture for vcvarsall.bat, such as amd64 or amd64_x86]
param([string] $Arch = "amd64")
$ErrorActionPreference = "Stop"

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -property installationPath `
    -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64
if (-not $vs) {
    throw "No Visual Studio with the C++ tools"
}

# In a file, which avoids quoting the path for cmd
$script = Join-Path $env:RUNNER_TEMP "setup-msvc.cmd"
@"
@call "$vs\VC\Auxiliary\Build\vcvarsall.bat" $Arch
@if errorlevel 1 exit /b 1
@echo ---
@set
"@ | Set-Content $script
$output = & cmd /d /c $script
$start = [array]::IndexOf($output, "---")
if ($LASTEXITCODE -ne 0 -or $start -lt 0) {
    throw "vcvarsall.bat failed:`n$($output -join "`n")"
}

# Only what it changed
foreach ($line in $output[($start + 1)..($output.Count - 1)]) {
    $name, $value = $line -split "=", 2
    if ($name -and [Environment]::GetEnvironmentVariable($name) -cne $value) {
        "$name=$value" >> $env:GITHUB_ENV
        Set-Item "env:$name" $value
    }
}
Write-Output "$vs, $Arch"
Write-Output (Get-Command cl).Source
