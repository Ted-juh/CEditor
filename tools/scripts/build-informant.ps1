# build-informant.ps1 — builds INFOrmant on Windows and runs its tests (Modus Operandi plan, step 3).
#
# Started by build-informant.cmd at the repository root. Four steps, each stopping the run if it fails:
#   1. the page:    npm ci (only when CE\web\node_modules is missing), then npm run build:informant
#   2. configure:   CE\informant on its own, with MSVC and Ninja from the Visual Studio C++ workload
#   3. build:       build\informant\INFOrmant.exe, one file with the page built in
#   4. test:        ctest, INFOrmant's unit tests and the check that it holds no JUCE
#
# The JACK end-to-end test is Linux only. On Windows the MIDI itself is checked by hand: README.md
# in CE\informant lists what to try.

param(
    [ValidateSet('Release', 'Debug')]
    [string]$Configuration = 'Release'
)

$ErrorActionPreference = 'Stop'
$repo = Resolve-Path (Join-Path $PSScriptRoot '..\..')
$web = Join-Path $repo 'CE\web'
$source = Join-Path $repo 'CE\informant'
$buildDir = Join-Path $repo 'build\informant'

function Find-VcVars64 {
    $vsWhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path $vsWhere) {
        $installPath = & $vsWhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if ($installPath) {
            $candidate = Join-Path $installPath 'VC\Auxiliary\Build\vcvars64.bat'
            if (Test-Path $candidate) { return $candidate }
        }
    }
    throw 'Could not find vcvars64.bat. Install the Visual Studio "Desktop development with C++" workload first.'
}

function Invoke-Step([string]$name, [scriptblock]$block) {
    Write-Host ''
    Write-Host "== $name" -ForegroundColor Cyan
    & $block
    if ($LASTEXITCODE) { throw "$name failed (exit code $LASTEXITCODE)." }
}

Push-Location $web
try {
    if (-not (Test-Path (Join-Path $web 'node_modules'))) {
        Invoke-Step 'Installing the web packages (npm ci)' { npm ci }
    }
    Invoke-Step 'Building the INFOrmant page' { npm run build:informant }
} finally {
    Pop-Location
}

$vcvars = Find-VcVars64
Write-Host "Using vcvars: $vcvars"

# One cmd.exe for all three, so the compiler environment vcvars sets up is there for each.
$cmd = "`"$vcvars`" >nul && " +
       "cmake -S `"$source`" -B `"$buildDir`" -G Ninja -DCMAKE_BUILD_TYPE=$Configuration && " +
       "cmake --build `"$buildDir`" && " +
       "ctest --test-dir `"$buildDir`" --output-on-failure"
Invoke-Step 'Configuring, building and testing INFOrmant' { cmd /c $cmd }

$exe = Join-Path $buildDir 'INFOrmant.exe'
Write-Host ''
Write-Host "INFOrmant is ready: $exe" -ForegroundColor Green
Write-Host 'Its settings are kept in %APPDATA%\Modus Operandi\INFOrmant.'
