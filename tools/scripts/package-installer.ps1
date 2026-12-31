param(
    [ValidateSet("Release")]
    [string]$Configuration = "Release",
    [string]$Version = "",
    [string]$WebView2InstallerPath = "",
    [switch]$StageOnly,
    # Which checks to run on the way (Invoke-BuildChecks.ps1): build-conspire.cmd asks.
    [ValidateSet("None", "Quick", "All")]
    [string]$Checks = "None"
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

if (-not $env:CMAKE_BUILD_PARALLEL_LEVEL) {
    $env:CMAKE_BUILD_PARALLEL_LEVEL = "24"
}

function Get-RepoRoot {
    return (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
}

function Get-ProjectVersion {
    $cmakeLists = Join-Path (Get-RepoRoot) "CE\conspire\CMakeLists.txt"
    $match = Select-String -Path $cmakeLists -Pattern 'project\s*\(\s*CONspire\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)'

    if ($match -and $match.Matches.Count -gt 0) {
        return $match.Matches[0].Groups[1].Value
    }

    throw "Could not determine the project version from CE\conspire\CMakeLists.txt."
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

    throw "Could not locate vcvars64.bat. Install the Visual Studio C++ workload first."
}

function Find-InnoCompiler {
    $candidates = @(
        (Join-Path ${env:ProgramFiles(x86)} "Inno Setup 6\ISCC.exe"),
        (Join-Path ${env:ProgramFiles} "Inno Setup 6\ISCC.exe")
    )

    foreach ($candidate in $candidates) {
        if (Test-Path $candidate) {
            return $candidate
        }
    }

    $command = Get-Command ISCC.exe -ErrorAction SilentlyContinue
    if ($command) {
        return $command.Source
    }

    return $null
}

. (Join-Path $PSScriptRoot "Find-VcRedist.ps1")

. (Join-Path $PSScriptRoot "Invoke-Logged.ps1")
. (Join-Path $PSScriptRoot "Sync-WebDependencies.ps1")
. (Join-Path $PSScriptRoot "Invoke-BuildChecks.ps1")

function Reset-Directory([string]$Path) {
    $resolved = [System.IO.Path]::GetFullPath($Path)
    $packageRoot = [System.IO.Path]::GetFullPath((Join-Path (Get-RepoRoot) "build\package")) + [System.IO.Path]::DirectorySeparatorChar
    if (-not $resolved.StartsWith($packageRoot, [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "Refusing to clear a directory outside build\package: $resolved"
    }
    if (Test-Path $Path) {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }

    New-Item -ItemType Directory -Path $Path -Force | Out-Null
}

function Build-Frontend([string]$RepoRoot) {
    $frontendRoot = Join-Path $RepoRoot "CE\web"

    # Always rebuild the UI bundle. The previous "skip if dist looks fresh"
    # shortcut caused stale-UI bugs (a pulled fix would never reach the build),
    # so correctness wins over the few seconds saved.
    Sync-WebDependencies $frontendRoot

    Write-Host "Building frontend bundle (fresh build)..."
    Push-Location $frontendRoot
    try {
        Invoke-Logged 'npm run build'
        if ($LASTEXITCODE -ne 0) {
            throw "Frontend build failed."
        }
        # The root build also builds INFOrmant, which bakes its own page in at configure time.
        Invoke-Logged 'npm run build:informant'
        if ($LASTEXITCODE -ne 0) {
            throw "INFOrmant page build failed."
        }
    }
    finally {
        Pop-Location
    }
}

function Build-And-Stage-Native([string]$RepoRoot, [string]$StageDir, [string]$Configuration) {
    $vcvars = Find-VcVars64
    Write-Host "Using vcvars: $vcvars"
    $buildDir = Join-Path $RepoRoot "build\package\build"

    Reset-Directory $buildDir

    Push-Location $RepoRoot
    try {
        # The root CMakeLists.txt builds every program; only CONspire is installed here. The
        # exported player ships as ready-built templates (Build-And-Stage-Templates, below).
        # With checks on, everything is built so ctest has every test to run.
        $target = if ($Checks -eq "None") { "--target CONspire" } else { "" }
        # The build's release day: a licence includes the builds released up to its own date
        # (CE/core/licensing). The day the installer is packaged is the day it is released.
        $releaseDate = (Get-Date).ToUniversalTime().ToString("yyyy-MM-dd")
        $cmd = "`"$vcvars`" && cmake -S . -B `"$buildDir`" -G `"Ninja Multi-Config`" -DCONSPIRE_RELEASE_DATE=$releaseDate && cmake --build `"$buildDir`" --config $Configuration $target && cmake --install `"$buildDir`" --config $Configuration --component CONspire --prefix `"$StageDir`""
        Invoke-Logged $cmd

        if ($LASTEXITCODE -ne 0) {
            throw "Native build or staging failed ($Configuration)."
        }
    }
    finally {
        Pop-Location
    }

    Invoke-NativeChecks -BuildDir $buildDir -Vcvars $vcvars -Configuration $Configuration -Checks $Checks
}

function Build-And-Stage-Templates([string]$RepoRoot, [string]$StageDir, [string]$Configuration) {
    # Each player reads its identity, panel and profile data at load.
    $vcvars = Find-VcVars64
    $buildDir = Join-Path $RepoRoot "build\package\template"
    $templatesDir = Join-Path $StageDir "templates"

    Reset-Directory $buildDir
    Reset-Directory $templatesDir

    Push-Location $RepoRoot
    try {
        $cmd = "`"$vcvars`" && cmake -S CE/plugin-probe -B `"$buildDir`" -G Ninja -DCMAKE_BUILD_TYPE=$Configuration -DCONSPIRE_TEMPLATE_PLAYER=ON && cmake --build `"$buildDir`" --target PanelProbe_vst3 PanelProbe_clap PanelLV2 PanelPlayer"
        Invoke-Logged $cmd

        if ($LASTEXITCODE -ne 0) {
            throw "Template player build failed ($Configuration)."
        }
    }
    finally {
        Pop-Location
    }

    Copy-PlayerTemplates -BuildDir $buildDir -TemplatesDir $templatesDir
}

function Copy-PlayerTemplates([string]$BuildDir, [string]$TemplatesDir) {
    # The VST3 and CLAP targets put their Windows outputs in format folders. The other two
    # targets write directly to plugins. Keep the VST3 and LV2 bundles intact.
    foreach ($player in @(
        "VST3\ConspireTemplate.vst3",
        "CLAP\ConspireTemplate.clap",
        "ConspireTemplate.lv2",
        "ConspireTemplate.exe",
        # The notices of the one-file CLAP and standalone; the exporter copies them beside each export.
        # The VST3 and LV2 bundles carry their own.
        "THIRD-PARTY-NOTICES.txt"
    )) {
        Copy-Item -LiteralPath (Join-Path $BuildDir "plugins\$player") -Destination $TemplatesDir -Recurse -Force -ErrorAction Stop
    }
}

function Assert-InstallerStage([string]$StageDir) {
    # CMake installs the profiles and page. Check the installed tree, without
    # letting a checkout or an empty bundle hide a missing file.
    foreach ($relative in @(
        "CONspire.exe",
        "web\dist\index.html",
        "CE\profiles\test\test-cc-synth.mo-device.json",
        "tools\node\node.exe",
        "tools\scripts\export-panel-template.mjs",
        "templates\ConspireTemplate.vst3\Contents\x86_64-win\ConspireTemplate.vst3",
        "templates\ConspireTemplate.clap",
        "templates\ConspireTemplate.lv2\player.dll",
        "templates\ConspireTemplate.exe",
        "templates\THIRD-PARTY-NOTICES.txt",
        "templates\ConspireTemplate.vst3\Contents\Resources\THIRD-PARTY-NOTICES.txt",
        "templates\ConspireTemplate.lv2\THIRD-PARTY-NOTICES.txt",
        "THIRD-PARTY-NOTICES.txt",
        "tools\node\LICENSE.txt"
    )) {
        $file = Join-Path $StageDir $relative
        if (-not (Test-Path -LiteralPath $file -PathType Leaf) -or (Get-Item -LiteralPath $file).Length -eq 0) {
            throw "Missing or empty installer file: $file"
        }
    }
}

function Stage-ExportPipeline([string]$RepoRoot, [string]$StageDir) {
    # Stage the export pipeline + toolchain provisioning SCRIPTS (never the provisioned binaries — those
    # are downloaded on demand). This makes Settings -> Scripting Toolchains work in the installed app and
    # gives the installer's language components something to provision into. A source build also
    # needs the C++ build environment (source + CMake + a compiler); that is a separate "developer install"
    # and is not staged here — see docs/design/windows-installer.md.
    $toolsSrc = Join-Path $RepoRoot "tools"
    $toolsDst = Join-Path $StageDir "tools"

    $scriptsDst = Join-Path $toolsDst "scripts"
    New-Item -ItemType Directory -Path $scriptsDst -Force | Out-Null
    Copy-Item (Join-Path $toolsSrc "scripts\*") -Destination $scriptsDst -Recurse -Force

    # Keep one source of identity rules, but ship their runtime copies with the exporter.
    # An installed app has web/dist, not the frontend source checkout. They keep the layout they have
    # under CE/web/src/CE_Application, so their own imports (../product.js) find what they import;
    # test/stagedExporterImports.test.js fails when a helper imports a file this list leaves out.
    $sharedDst = Join-Path $scriptsDst "shared"
    foreach ($helper in @("product.js", "utils\exportIdentity.js", "utils\panelIdentityInputs.js")) {
        $helperDst = Join-Path $sharedDst $helper
        New-Item -ItemType Directory -Path (Split-Path $helperDst) -Force | Out-Null
        Copy-Item -LiteralPath (Join-Path $RepoRoot "CE\web\src\CE_Application\$helper") -Destination $helperDst -Force
    }
    '{"type":"module"}' | Set-Content -LiteralPath (Join-Path $sharedDst "package.json") -Encoding UTF8

    # Toolchain provisioning scripts only: the top-level files (manifest.json, *.mjs, provision.cmd/.sh,
    # *.cmake, README). Get-ChildItem -File skips the provisioned binary subdirs (llvm-mingw/, dotnet/, ...).
    $tcDst = Join-Path $toolsDst "toolchains"
    New-Item -ItemType Directory -Path $tcDst -Force | Out-Null
    Get-ChildItem (Join-Path $toolsSrc "toolchains") -File | Copy-Item -Destination $tcDst -Force

    # The Blender add-on, installed in Blender from this file (Edit > Preferences > Add-ons > Install):
    # it writes a knob's objects as a layered PSD for File > New Component from Photoshop Artwork. Its
    # test (test_conspire_layers.py) is for the repository, not for an installed CONspire.
    $blenderDst = Join-Path $toolsDst "blender"
    New-Item -ItemType Directory -Path $blenderDst -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $toolsSrc "blender\conspire_layers.py") -Destination $blenderDst -Force

    # The Figma plugin, imported in Figma from its manifest (Plugins > Development > Import plugin from
    # manifest): it saves a frame as an SVG for File > New Component from Vector Artwork.
    $figmaDst = Join-Path $toolsDst "figma-plugin"
    New-Item -ItemType Directory -Path $figmaDst -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $toolsSrc "figma-plugin\manifest.json") -Destination $figmaDst -Force
    Copy-Item -LiteralPath (Join-Path $toolsSrc "figma-plugin\code.js") -Destination $figmaDst -Force
    Copy-Item -LiteralPath (Join-Path $toolsSrc "figma-plugin\ui.html") -Destination $figmaDst -Force

    Write-Host "Staged export pipeline + toolchain scripts + Blender add-on + Figma plugin -> $toolsDst"
}

function Stage-NodeRuntime([string]$StageDir) {
    # Bundle a Node runtime beside the app (tools\node\node.exe). The app's findNodeExecutable() and the
    # installer's provision.cmd both prefer it, so toolchain provisioning + management work on a clean
    # machine with NO system Node. Windows node.exe is self-contained (depends only on system DLLs), so a
    # single-file copy of the build machine's node is sufficient and pins the bundled Node to the build's.
    $nodeCommand = Get-Command node -ErrorAction SilentlyContinue
    if (-not $nodeCommand) {
        throw "node.exe is required to package an installer with working export and toolchain management."
    }
    $node = $nodeCommand.Source

    $nodeDst = Join-Path $StageDir "tools\node"
    New-Item -ItemType Directory -Path $nodeDst -Force | Out-Null
    Copy-Item -LiteralPath $node -Destination (Join-Path $nodeDst "node.exe") -Force
    # Node's licence (MIT, with the licences of what node.exe bundles) must travel with node.exe.
    # The official Windows installer puts it beside the program.
    $nodeLicence = Join-Path (Split-Path $node) "LICENSE"
    if (-not (Test-Path -LiteralPath $nodeLicence -PathType Leaf)) {
        throw "Node's LICENSE is not beside $node. Install Node from nodejs.org, whose installer puts it there."
    }
    Copy-Item -LiteralPath $nodeLicence -Destination (Join-Path $nodeDst "LICENSE.txt") -Force
    Write-Host "Bundled Node runtime: $node -> $nodeDst\node.exe"
}

function Copy-OptionalPrerequisites([string]$RepoRoot, [string]$StageDir, [string]$WebView2InstallerPath) {
    $vcRedist = Find-VcRedist
    if ($vcRedist) {
        Copy-Item -LiteralPath $vcRedist -Destination (Join-Path $StageDir "vc_redist.x64.exe") -Force
        Write-Host "Bundled VC++ redistributable: $vcRedist"
    }
    else {
        Write-Warning "vc_redist.x64.exe was not found. The installer will not bundle the VC++ runtime."
    }

    $installer = $WebView2InstallerPath
    if ([string]::IsNullOrWhiteSpace($installer)) {
        $installer = Join-Path $RepoRoot "tools\installer\thirdparty\MicrosoftEdgeWebView2RuntimeInstallerX64.exe"
    }

    if (Test-Path $installer) {
        Copy-Item -LiteralPath $installer -Destination (Join-Path $StageDir "MicrosoftEdgeWebView2RuntimeInstallerX64.exe") -Force
        Write-Host "Bundled WebView2 standalone installer: $installer"
    }
    else {
        Write-Warning "MicrosoftEdgeWebView2RuntimeInstallerX64.exe was not found. Place it at tools\\installer\\thirdparty\\MicrosoftEdgeWebView2RuntimeInstallerX64.exe or pass -WebView2InstallerPath."
    }
}

function Compile-InnoInstaller([string]$RepoRoot, [string]$StageDir, [string]$OutputDir, [string]$Version) {
    $iscc = Find-InnoCompiler
    if (-not $iscc) {
        Write-Warning "Inno Setup 6 was not found. The staged app is ready at $StageDir, but no .exe installer was built."
        return
    }

    $scriptPath = Join-Path $RepoRoot "tools\installer\CONspire.iss"
    & $iscc "/DMyAppVersion=$Version" "/DMySourceDir=$StageDir" "/DMyOutputDir=$OutputDir" $scriptPath | Out-Host

    if ($LASTEXITCODE -ne 0) {
        throw "Inno Setup compilation failed."
    }
}

$repoRoot = Get-RepoRoot
# All installer-pipeline artifacts live under build\package\ (kept apart from build\native, the dev tree):
#   build\package\build          - the cmake/compiler work tree (wiped each run)
#   build\package\stage\CONspire  - the assembled install tree (exactly what ships)
#   build\package\installer      - the final CONspire-Setup-<ver>.exe
$stageDir = Join-Path $repoRoot "build\package\stage\CONspire"
$outputDir = Join-Path $repoRoot "build\package\installer"

if ([string]::IsNullOrWhiteSpace($Version)) {
    $Version = Get-ProjectVersion
}

Reset-Directory $stageDir
New-Item -ItemType Directory -Path $outputDir -Force | Out-Null

Build-Frontend -RepoRoot $repoRoot
Invoke-WebChecks -WebRoot (Join-Path $repoRoot "CE\web") -Checks $Checks
Build-And-Stage-Native -RepoRoot $repoRoot -StageDir $stageDir -Configuration $Configuration
Build-And-Stage-Templates -RepoRoot $repoRoot -StageDir $stageDir -Configuration $Configuration
Stage-ExportPipeline -RepoRoot $repoRoot -StageDir $stageDir
Stage-NodeRuntime -StageDir $stageDir
Copy-OptionalPrerequisites -RepoRoot $repoRoot -StageDir $stageDir -WebView2InstallerPath $WebView2InstallerPath

Assert-InstallerStage -StageDir $stageDir

if ($StageOnly) {
    Write-Host "Staged install files at: $stageDir"
    exit 0
}

Compile-InnoInstaller -RepoRoot $repoRoot -StageDir $stageDir -OutputDir $outputDir -Version $Version
Write-Host "Installer output directory: $outputDir"
if ($Checks -ne "None") {
    Write-Host "Checks ($Checks): all passed."
}
