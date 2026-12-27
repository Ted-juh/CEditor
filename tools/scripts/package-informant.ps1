# package-informant.ps1 — builds INFOrmant and its Windows installer (Modus Operandi plan, step 8).
#
#   powershell -ExecutionPolicy Bypass -File .\tools\scripts\package-informant.ps1
#
# 1. build-informant.ps1: the page, the program (build\informant\INFOrmant.exe) and its tests.
# 2. Inno Setup 6 compiles tools\installer\INFOrmant.iss into build\package\installer\
#    INFOrmant-Setup-<version>.exe, the version being CE\informant's CMake project version.
#
# The offline WebView2 installer goes in too when it is at
# tools\installer\thirdparty\MicrosoftEdgeWebView2RuntimeInstallerX64.exe (as for HoSTage); the
# installer then installs WebView2 only where it is missing. Without it, Windows 11 has WebView2
# already, and INFOrmant itself says where to get it on a PC without.

param(
    [switch]$SkipBuild
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$script = Join-Path $repo 'tools\installer\INFOrmant.iss'
$program = Join-Path $repo 'build\informant\INFOrmant.exe'
$output = Join-Path $repo 'build\package\installer'
$webView = Join-Path $repo 'tools\installer\thirdparty\MicrosoftEdgeWebView2RuntimeInstallerX64.exe'

function Find-InnoCompiler {
    foreach ($candidate in @((Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'),
                             (Join-Path ${env:ProgramFiles} 'Inno Setup 6\ISCC.exe'))) {
        if (Test-Path -LiteralPath $candidate) { return $candidate }
    }
    $command = Get-Command ISCC.exe -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }
    return $null
}

$cmake = Get-Content -Raw -LiteralPath (Join-Path $repo 'CE\informant\CMakeLists.txt')
if ($cmake -notmatch 'project\s*\(\s*INFOrmant\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)') {
    throw 'Could not read the version from CE\informant\CMakeLists.txt.'
}
$version = $Matches[1]

if (-not $SkipBuild) {
    & (Join-Path $PSScriptRoot 'build-informant.ps1') -Configuration Release
}
if (-not (Test-Path -LiteralPath $program)) { throw "$program is not there. Build INFOrmant first." }

$iscc = Find-InnoCompiler
if (-not $iscc) { throw 'Inno Setup 6 was not found. Install it from https://jrsoftware.org/isdl.php and run this again.' }
if (-not (Test-Path -LiteralPath $webView)) {
    Write-Warning "The offline WebView2 installer is not at $webView, so the installer will not carry it. On a PC without WebView2 it will say so and point to Microsoft's download."
}

New-Item -ItemType Directory -Force -Path $output | Out-Null
$haveWebView = if (Test-Path -LiteralPath $webView) { '1' } else { '0' }
& $iscc "/DMyAppVersion=$version" "/DHaveWebView2=$haveWebView" "/DMySourceDir=$(Split-Path $program)" "/DMyOutputDir=$output" "/DMyWebView2Installer=$webView" $script | Out-Host
if ($LASTEXITCODE) { throw "Compiling the INFOrmant installer failed (exit code $LASTEXITCODE)." }
Write-Host ''
Write-Host "INFOrmant installer: $(Join-Path $output "INFOrmant-Setup-$version.exe")" -ForegroundColor Green
