# Exercise the packaging functions without running the Windows build.
$ErrorActionPreference = 'Stop'
$errors = $null
$script = Join-Path $PSScriptRoot '..\scripts\package-installer.ps1'
$ast = [System.Management.Automation.Language.Parser]::ParseFile($script, [ref]$null, [ref]$errors)
if ($errors) { throw ($errors -join "`n") }
$ast.FindAll({
    param($node)
    $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
        $node.Name -in @('Copy-PlayerTemplates', 'Assert-InstallerStage')
}, $false) | ForEach-Object { Invoke-Expression $_.Extent.Text }

$root = Join-Path ([IO.Path]::GetTempPath()) ("CONspire stage " + [guid]::NewGuid())
try {
    $stage = Join-Path $root 'stage'
    $templates = Join-Path $stage 'templates'
    New-Item -ItemType Directory -Path $templates -Force | Out-Null
    foreach ($path in @(
        'plugins/VST3/ConspireTemplate.vst3/Contents/x86_64-win/ConspireTemplate.vst3',
        'plugins/CLAP/ConspireTemplate.clap',
        'plugins/ConspireTemplate.lv2/player.dll',
        'plugins/ConspireTemplate.exe',
        'stage/CONspire.exe',
        'stage/web/dist/index.html',
        'stage/CE/profiles/test/test-cc-synth.mo-device.json',
        'stage/tools/node/node.exe',
        'stage/tools/scripts/export-panel-template.mjs'
    )) {
        New-Item -ItemType File -Path (Join-Path $root $path) -Value 'fixture' -Force | Out-Null
    }
    Copy-PlayerTemplates -BuildDir $root -TemplatesDir $templates
    Assert-InstallerStage $stage
    foreach ($file in (Get-ChildItem -LiteralPath $stage -File -Recurse)) {
        foreach ($state in @('empty', 'missing')) {
            if ($state -eq 'empty') { [IO.File]::WriteAllText($file.FullName, '') }
            else { Remove-Item -LiteralPath $file.FullName }
            try {
                Assert-InstallerStage $stage
                throw "Accepted $state file $file"
            } catch {
                if ($_.Exception.Message -ne "Missing or empty installer file: $($file.FullName)") { throw }
            }
        }
        [IO.File]::WriteAllText($file.FullName, 'fixture')
    }
    Write-Host 'Windows stage checks passed'
} finally {
    if (Test-Path -LiteralPath $root) { Remove-Item -LiteralPath $root -Recurse -Force }
}
