param(
    [ValidateSet("Release")]
    [string]$Configuration = "Release",
    [string]$Version = "",
    [string]$WebView2InstallerPath = "",
    [switch]$StageOnly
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
    $cmakeLists = Join-Path (Get-RepoRoot) "CMakeLists.txt"
    $match = Select-String -Path $cmakeLists -Pattern 'project\s*\(\s*CEditor\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)\s*\)'

    if ($match -and $match.Matches.Count -gt 0) {
        return $match.Matches[0].Groups[1].Value
    }

    throw "Could not determine the project version from CMakeLists.txt."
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

# Runs a command line through cmd and sends everything it prints, errors too, through the host.
# build-ceditor.cmd records this session as a transcript, and a transcript keeps only what passes
# through the host: a tool run bare wrote straight to the console, so the log promised the full
# output and held none of the compiler's (2026-12-14: seven warnings on screen, none in the log).
# The streams are joined inside cmd, not by PowerShell, which under $ErrorActionPreference = "Stop"
# turns a tool's first line on stderr into a terminating error.
function Invoke-Logged([string]$CommandLine) {
    cmd /c "($CommandLine) 2>&1" | Out-Host
}

# vcvars64.bat calls vswhere.exe by name, and where it is not on PATH every build began with
# "'vswhere.exe' is not recognized". It lives with the Visual Studio Installer.
$vsInstallerDir = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer"
if ((Test-Path (Join-Path $vsInstallerDir "vswhere.exe")) -and ($env:PATH -notlike "*$vsInstallerDir*")) {
    $env:PATH = "$env:PATH;$vsInstallerDir"
}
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
    if (-not (Test-Path (Join-Path $frontendRoot "node_modules"))) {
        Write-Host "Installing frontend dependencies (npm ci)..."
        Push-Location $frontendRoot
        try {
            Invoke-Logged 'npm ci'
            if ($LASTEXITCODE -ne 0) {
                throw "npm ci failed."
            }
        }
        finally {
            Pop-Location
        }
    }

    Write-Host "Building frontend bundle (fresh build)..."
    Push-Location $frontendRoot
    try {
        Invoke-Logged 'npm run build'
        if ($LASTEXITCODE -ne 0) {
            throw "Frontend build failed."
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
        # CE_VST_GENERIC_PLAYER: the installer ships the player without a panel baked in — the
        # export pipeline bakes one per panel later. Saying so turns the no-panel warning into a
        # status line, so a packaging run that warns is a run worth reading.
        $cmd = "`"$vcvars`" && cmake -S . -B `"$buildDir`" -G `"Ninja Multi-Config`" -DCEDITOR_DEV_MODE=OFF -DCEDITOR_SCRIPTING=ON -DCE_VST_GENERIC_PLAYER=ON && cmake --build `"$buildDir`" --config $Configuration && cmake --install `"$buildDir`" --config $Configuration --component CEditor --prefix `"$StageDir`""
        Invoke-Logged $cmd

        if ($LASTEXITCODE -ne 0) {
            throw "Native build or staging failed ($Configuration)."
        }
    }
    finally {
        Pop-Location
    }
}

# SHA-256 of a file as lowercase hex, straight from .NET. Not Get-FileHash: in Windows PowerShell
# 5.1 that is a function in the Utility module's script part, and on a machine whose PSModulePath
# has been changed (PowerShell 7 installed, an IDE's terminal, a user-level override) only the
# module's compiled half loads, so Write-Host works and Get-FileHash is "not recognized" -- after
# a full native build has already run.
function Get-Sha256Hex([string]$Path) {
    $sha = [System.Security.Cryptography.SHA256]::Create()
    $stream = [System.IO.File]::OpenRead($Path)
    try {
        return [System.BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-', '').ToLowerInvariant()
    }
    finally {
        $stream.Dispose()
        $sha.Dispose()
    }
}

function Archive-PrivateWorkerSymbols([string]$BuildDir, [string]$SymbolsRoot,
                                      [string]$Version, [string]$Configuration) {
    # These files are for support/development only. They deliberately live beside the packaging
    # tree rather than below StageDir, so neither cmake --install nor Inno can ship them by accident.
    $workerExe = Join-Path $BuildDir "$Configuration\CEditorPluginWorker.exe"
    $workerPdb = Join-Path $BuildDir "symbols\$Configuration\CEditorPluginWorker.pdb"
    if (-not (Test-Path -LiteralPath $workerExe)) {
        throw "Could not archive worker symbols: $workerExe is missing."
    }
    if (-not (Test-Path -LiteralPath $workerPdb)) {
        throw "Could not archive worker symbols: $workerPdb is missing."
    }

    $exeHash = Get-Sha256Hex $workerExe
    $pdbHash = Get-Sha256Hex $workerPdb
    $archiveDir = Join-Path (Join-Path $SymbolsRoot $Version) $exeHash.Substring(0, 16)
    New-Item -ItemType Directory -Path $archiveDir -Force | Out-Null
    Copy-Item -LiteralPath $workerPdb -Destination (Join-Path $archiveDir "CEditorPluginWorker.pdb") -Force

    $manifest = [ordered]@{
        schemaVersion = 1
        visibility = "private-not-shipped"
        product = [ordered]@{ name = "CEditor"; version = $Version }
        binary = [ordered]@{ name = "CEditorPluginWorker.exe"; sha256 = $exeHash }
        symbols = [ordered]@{ name = "CEditorPluginWorker.pdb"; sha256 = $pdbHash }
    }
    $manifest | ConvertTo-Json -Depth 4 |
        Set-Content -LiteralPath (Join-Path $archiveDir "symbols.json") -Encoding UTF8
    Write-Host "Archived private worker symbols: $archiveDir (not staged)"
}

function Build-And-Stage-Templates([string]$RepoRoot, [string]$StageDir, [string]$Configuration) {
    # The prebuilt player templates -- what makes the installed app able to export with no compiler.
    #
    # A template player takes its identity AND its panel from the single .cepanel beside it
    # (CE/src/Export/PanelIdentitySidecar.h), so exporting becomes: copy one of these, write the
    # panel inside it. The ids it reports are byte-identical to the ones a per-panel relink would
    # have produced, so a session saved against an older compiled export keeps finding its plugin.
    #
    # This is a SECOND build of the player, because the template flag changes how it identifies
    # itself and the generic player staged above must stay as it is. It costs one more link; the
    # payoff is that an install without Visual Studio can export at all, which it previously could
    # not by design.
    #
    # One VST3, one CLAP and one LV2 binary serve every panel (CE/src/Export/Vst3SidecarIdentity.h,
    # ClapSidecarIdentity.h, Lv2SidecarIdentity.h). An LV2 bundle's .ttl manifests carry its identity
    # on disk; the exporter writes them again per export with juce_lv2_helper, staged below.
    $vcvars = Find-VcVars64
    $buildDir = Join-Path $RepoRoot "build\package\template"
    $templatesDir = Join-Path $StageDir "templates"

    Reset-Directory $buildDir
    Reset-Directory $templatesDir

    Push-Location $RepoRoot
    try {
        $cmd = "`"$vcvars`" && cmake -S . -B `"$buildDir`" -G `"Ninja Multi-Config`" -DCEDITOR_DEV_MODE=OFF -DCEDITOR_SCRIPTING=ON -DCEDITOR_TEMPLATE_PLAYER=ON -DCE_VST_GENERIC_PLAYER=ON && cmake --build `"$buildDir`" --config $Configuration --target CEditorPlayerVST_VST3 CEditorPlayerVST_CLAP CEditorPlayerVST_LV2"
        Invoke-Logged $cmd

        if ($LASTEXITCODE -ne 0) {
            throw "Template player build failed ($Configuration)."
        }
    }
    finally {
        Pop-Location
    }

    # Copy the artefacts out by extension rather than by name: JUCE names them from
    # CE_VST_PRODUCT_NAME, and the exporter finds a template by extension anyway.
    $artefacts = Join-Path $buildDir "CEditorPlayerVST_artefacts\$Configuration"
    # Only these have the runtime identity hook required for copying a template safely.
    foreach ($ext in @("vst3", "clap", "lv2")) {
        $formatDir = Join-Path $artefacts $ext.ToUpperInvariant()
        $bundles = @(Get-ChildItem -LiteralPath $formatDir -Filter "*.$ext")
        if ($bundles.Count -ne 1) {
            throw "Expected one $ext template in $formatDir; found $($bundles.Count)."
        }
        $bundles | ForEach-Object {
            Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $templatesDir $_.Name) -Recurse -Force
            Write-Host "Staged template: $($_.Name)"
        }
    }
}

function Stage-HostTemplate([string]$RepoRoot, [string]$StageDir, [string]$Configuration) {
    # HoSTage's own programs, for the Hostage tab to build products and make players from with
    # nothing but CEditor installed (CE/src/InstrumentHost/ProductBuilder.h and PlayerCreator.h;
    # docs/design/hostage-creator-editor-player.md, step 5). Build-And-Stage-Native built them with
    # everything else; this copies them out of that tree into templates\hostage\. The exporter's
    # template search lists templates\ for *.vst3, *.clap and *.lv2 and looks no deeper, so a
    # folder called hostage is never taken for a panel template.
    #
    # The scanner and the live worker are not copied: CEditor installs the same two programs beside
    # itself, and the tab takes them from there. Runs after Build-And-Stage-Templates, which empties
    # templates\.
    $buildDir = Join-Path $RepoRoot "build\package\build"
    $hostDir = Join-Path $StageDir "templates\hostage"
    Reset-Directory $hostDir

    $standaloneSrc = Join-Path $buildDir "CEHostStandalone_artefacts\$Configuration"
    # CMakeLists.txt copies the live plug-in worker beside every host target after it links, this
    # one included, so the folder holds CEditorPluginWorker.exe as well. It is CEditor's (above), not
    # the template's, and counting it made the first release-checks run stop here.
    $programs = @(Get-ChildItem -LiteralPath $standaloneSrc -Filter "*.exe" -File |
        Where-Object { $_.Name -ne "CEditorPluginWorker.exe" })
    if ($programs.Count -ne 1) {
        throw "Expected one HoSTage standalone in $standaloneSrc; found $($programs.Count)."
    }
    $standaloneDst = Join-Path $hostDir "Standalone"
    New-Item -ItemType Directory -Path $standaloneDst -Force | Out-Null
    Copy-Item -LiteralPath $programs[0].FullName -Destination $standaloneDst -Force

    $vst3Src = Join-Path $buildDir "CEHostVST3_artefacts\$Configuration\VST3"
    $bundles = @(Get-ChildItem -LiteralPath $vst3Src -Filter "*.vst3" -Directory)
    if ($bundles.Count -ne 1) {
        throw "Expected one HoSTage VST3 bundle in $vst3Src; found $($bundles.Count)."
    }
    $vst3Dst = Join-Path $hostDir "VST3"
    New-Item -ItemType Directory -Path $vst3Dst -Force | Out-Null
    Copy-Item -LiteralPath $bundles[0].FullName -Destination (Join-Path $vst3Dst $bundles[0].Name) -Recurse -Force

    Write-Host "Staged HoSTage template: $($programs[0].Name), $($bundles[0].Name)"
}

function Stage-ExportPipeline([string]$RepoRoot, [string]$StageDir) {
    # Stage the export pipeline + toolchain provisioning SCRIPTS (never the provisioned binaries — those
    # are downloaded on demand). This makes Settings -> Scripting Toolchains work in the installed app and
    # gives the installer's language components something to provision into. NOTE: a full VST3 export also
    # needs the C++ build environment (source + CMake + a compiler); that is a separate "developer install"
    # and is not staged here — see docs/design/windows-installer.md.
    $toolsSrc = Join-Path $RepoRoot "tools"
    $toolsDst = Join-Path $StageDir "tools"

    $scriptsDst = Join-Path $toolsDst "scripts"
    New-Item -ItemType Directory -Path $scriptsDst -Force | Out-Null
    Copy-Item (Join-Path $toolsSrc "scripts\*") -Destination $scriptsDst -Recurse -Force

    # Keep one source of identity rules, but ship their runtime copies with the exporter.
    # An installed app has web/dist, not the frontend source checkout.
    $sharedDst = Join-Path $scriptsDst "shared"
    New-Item -ItemType Directory -Path $sharedDst -Force | Out-Null
    foreach ($helper in @("exportIdentity.js", "panelIdentityInputs.js")) {
        Copy-Item -LiteralPath (Join-Path $RepoRoot "CE\web\src\CE_Application\utils\$helper") -Destination $sharedDst -Force
    }
    '{"type":"module"}' | Set-Content -LiteralPath (Join-Path $sharedDst "package.json") -Encoding UTF8

    $binDst = Join-Path $toolsDst "bin"
    New-Item -ItemType Directory -Path $binDst -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $RepoRoot "JUCE\bin\JUCE-8.0.7\juce_vst3_helper.exe") -Destination $binDst -Force
    # The LV2 helper writes a copied template's manifests per export (export-panel-template.mjs).
    Copy-Item -LiteralPath (Join-Path $RepoRoot "JUCE\bin\JUCE-8.0.7\juce_lv2_helper.exe") -Destination $binDst -Force

    # The script a product's installer is compiled from, when the Hostage tab builds a product on a
    # computer with Inno Setup (ProductBuilder.h). Without it a product is built as its folder.
    $installerDst = Join-Path $toolsDst "installer"
    New-Item -ItemType Directory -Path $installerDst -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $toolsSrc "installer\HostProductTemplate.iss") -Destination $installerDst -Force
    Copy-Item -LiteralPath (Join-Path $toolsSrc "installer\hostage.ico") -Destination $installerDst -Force

    Copy-Item -LiteralPath (Join-Path $toolsSrc "installer\hostage.svg") -Destination $installerDst -Force

    # Toolchain provisioning scripts only: the top-level files (manifest.json, *.mjs, provision.cmd/.sh,
    # *.cmake, README). Get-ChildItem -File skips the provisioned binary subdirs (llvm-mingw/, dotnet/, ...).
    $tcDst = Join-Path $toolsDst "toolchains"
    New-Item -ItemType Directory -Path $tcDst -Force | Out-Null
    Get-ChildItem (Join-Path $toolsSrc "toolchains") -File | Copy-Item -Destination $tcDst -Force

    # The Blender add-on, installed in Blender from this file (Edit > Preferences > Add-ons > Install):
    # it writes a knob's objects as a layered PSD for File > New Component from Photoshop Artwork. Its
    # test (test_ceditor_layers.py) is for the repository, not for an installed CEditor.
    $blenderDst = Join-Path $toolsDst "blender"
    New-Item -ItemType Directory -Path $blenderDst -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $toolsSrc "blender\ceditor_layers.py") -Destination $blenderDst -Force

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

    $scriptPath = Join-Path $RepoRoot "tools\installer\CEditor.iss"
    & $iscc "/DMyAppVersion=$Version" "/DMySourceDir=$StageDir" "/DMyOutputDir=$OutputDir" $scriptPath | Out-Host

    if ($LASTEXITCODE -ne 0) {
        throw "Inno Setup compilation failed."
    }
}

$repoRoot = Get-RepoRoot
# All installer-pipeline artifacts live under build\package\ (kept apart from build\native, the dev tree):
#   build\package\build          - the cmake/compiler work tree (DEV_MODE=OFF; wiped each run)
#   build\package\stage\CEditor  - the assembled install tree (exactly what ships)
#   build\package\installer      - the final CEditor-Setup-<ver>.exe
$stageDir = Join-Path $repoRoot "build\package\stage\CEditor"
$outputDir = Join-Path $repoRoot "build\package\installer"
$privateSymbolsDir = Join-Path $repoRoot "build\package\private-symbols"

if ([string]::IsNullOrWhiteSpace($Version)) {
    $Version = Get-ProjectVersion
}

Reset-Directory $stageDir
New-Item -ItemType Directory -Path $outputDir -Force | Out-Null

Build-Frontend -RepoRoot $repoRoot
Build-And-Stage-Native -RepoRoot $repoRoot -StageDir $stageDir -Configuration $Configuration
Archive-PrivateWorkerSymbols -BuildDir (Join-Path $repoRoot "build\package\build") `
    -SymbolsRoot $privateSymbolsDir -Version $Version -Configuration $Configuration
Build-And-Stage-Templates -RepoRoot $repoRoot -StageDir $stageDir -Configuration $Configuration
Stage-HostTemplate -RepoRoot $repoRoot -StageDir $stageDir -Configuration $Configuration
Stage-ExportPipeline -RepoRoot $repoRoot -StageDir $stageDir
Stage-NodeRuntime -StageDir $stageDir
Copy-OptionalPrerequisites -RepoRoot $repoRoot -StageDir $stageDir -WebView2InstallerPath $WebView2InstallerPath

if ($StageOnly) {
    Write-Host "Staged install files at: $stageDir"
    exit 0
}

Compile-InnoInstaller -RepoRoot $repoRoot -StageDir $stageDir -OutputDir $outputDir -Version $Version
Write-Host "Installer output directory: $outputDir"
