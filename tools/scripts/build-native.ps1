param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Debug",
    # The programs show CE\web\dist, and INFOrmant bakes in CE\web\dist-informant, so both are
    # rebuilt here by default; -SkipWeb is for when you just built them yourself.
    [switch]$SkipWeb,
    [switch]$HoSTageOnly,
    # The day this build is released (yyyy-MM-dd), for a build that goes to customers: a licence
    # includes the builds released up to its own date (CE/core/licensing). Empty, as for every
    # build made to work on, the build is included in every licence.
    [ValidatePattern('^(\d{4}-\d{2}-\d{2})?$')]
    [string]$ReleaseDate = ""
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "Invoke-Logged.ps1")
. (Join-Path $PSScriptRoot "Sync-WebDependencies.ps1")

function Get-RepoRoot {
    return (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
}

function Find-VcVars64 {
    $vsWhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vsWhere) {
        $installPath = & $vsWhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if ($installPath) {
            $candidate = Join-Path $installPath "VC\Auxiliary\Build\vcvars64.bat"
            if (Test-Path $candidate) {
                return $candidate
            }
        }
    }

    $fallbackRoots = @(
        "C:\Program Files\Microsoft Visual Studio\18\Community",
        "C:\Program Files\Microsoft Visual Studio\2022\Community"
    )

    foreach ($root in $fallbackRoots) {
        $candidate = Join-Path $root "VC\Auxiliary\Build\vcvars64.bat"
        if (Test-Path $candidate) {
            return $candidate
        }
    }

    throw "Could not locate vcvars64.bat. Install Visual Studio C++ workload first."
}

$vcvars = Find-VcVars64
Write-Host "Using vcvars: $vcvars"

$repoRoot = Get-RepoRoot

if ($HoSTageOnly) {
    if ($PSBoundParameters.ContainsKey("Configuration") -and $Configuration -ne "Release") {
        throw "The standalone HoSTage preset builds Release."
    }
    $Configuration = "Release"
}

if (-not $SkipWeb) {
    $webRoot = Join-Path $repoRoot "CE\web"
    Push-Location $webRoot
    try {
        Sync-WebDependencies $webRoot
        Write-Host "Building the web bundle (npm run build)..."
        Invoke-Logged 'npm run build'
        if ($LASTEXITCODE -ne 0) { throw "Web bundle build failed." }
        Invoke-Logged 'npm run build:informant'
        if ($LASTEXITCODE -ne 0) { throw "INFOrmant page build failed." }
    }
    finally {
        Pop-Location
    }
}

Push-Location $repoRoot
try {
    $configurePreset = if ($HoSTageOnly) { "hostage-windows" } else { "native" }
    $buildPreset = "$configurePreset-$($Configuration.ToLowerInvariant())"
    # -k 0: carry on past an error, so one run shows everything that is wrong and not just the first.
    $cmd = "`"$vcvars`" && cmake --preset $configurePreset -DCONSPIRE_RELEASE_DATE=$ReleaseDate && cmake --build --preset $buildPreset -- -k 0"
    Invoke-Logged $cmd
}
finally {
    Pop-Location
}

if ($LASTEXITCODE -ne 0) {
    throw "Native build failed (configuration: $Configuration)."
}

$sha = "unknown"
try { $sha = (& git -C $repoRoot rev-parse --short HEAD) } catch { }
Write-Host ""
Write-Host "Native build succeeded ($Configuration, source $sha)."
if ($HoSTageOnly) {
    Write-Host "HoSTage and its helpers: $repoRoot\build\hostage-windows\CE\hostage\Release"
    return
}
Write-Host "CONspire: $repoRoot\build\native\CE\conspire\$Configuration\CONspire.exe"
Write-Host "HoSTage:  $repoRoot\build\native\CE\hostage\$Configuration\HoSTage.exe"
