Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "Find-VcRedist.ps1")
. (Join-Path $PSScriptRoot "Invoke-Logged.ps1")
$repo = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$package = Join-Path $repo "build\hostage-windows-package"
$prereqs = Join-Path $package "prerequisites"
$output = Join-Path $repo "build\package\installer"
$vcRedist = Find-VcRedist
if (-not $vcRedist) { throw "Install the Visual Studio x64 VC++ redistributable before packaging." }
$webView = Join-Path $repo "tools\installer\thirdparty\MicrosoftEdgeWebView2RuntimeInstallerX64.exe"
if (-not (Test-Path -LiteralPath $webView)) { throw "Place the offline WebView2 x64 installer at $webView." }

Push-Location (Join-Path $repo "CE\web")
try {
    Invoke-Logged 'npm ci'
    if ($LASTEXITCODE) { throw "Installing locked web dependencies failed." }
    $tests = @(Get-ChildItem test\hostage*.test.js | ForEach-Object { $_.FullName })
    $tests += (Resolve-Path test\hostProductBuild.test.js).Path
    & node --import ./test/support/register-svelte.mjs --test @tests | Out-Host
    if ($LASTEXITCODE) { throw "HoSTage tests failed." }
} finally { Pop-Location }

# The day the package is made is the day the build is released, which is what a licence's
# update date is compared with.
& (Join-Path $PSScriptRoot "build-native.ps1") -HoSTageOnly -ReleaseDate ((Get-Date).ToUniversalTime().ToString("yyyy-MM-dd"))
New-Item -ItemType Directory -Force -Path $prereqs | Out-Null
Copy-Item -LiteralPath $vcRedist, $webView -Destination $prereqs -Force
& node (Join-Path $PSScriptRoot "build-host-product.mjs") `
    --project (Join-Path $repo "tools\installer\hostage-windows.json") --official-hostage `
    --build-dir (Join-Path $repo "build\hostage-windows") --out $package `
    --prerequisites-dir $prereqs --installer-dir $output | Out-Host
if ($LASTEXITCODE) { throw "Compiling the HoSTage installer failed." }
