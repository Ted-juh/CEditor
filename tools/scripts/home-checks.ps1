# Windows PowerShell 5.1. Run from the checkout you want to test.
[CmdletBinding()]
param(
    [string] $Branch,
    [string[]] $Only = @('web', 'cxx', 'browser', 'behavior', 'release-hint'),
    [switch] $WhatIf
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$web = Join-Path $root 'CE/web'
$parts = $Only -split ','
foreach ($part in $parts) {
    if ($part -notin 'web','cxx','browser','behavior','release-hint') {
        throw "Unknown check '$part'. Choose web, cxx, browser, behavior or release-hint."
    }
}
$summary = New-Object 'System.Collections.Generic.List[string]'
$script:failed = $false

function Invoke-HomeStep([string] $Name, [string] $Directory, [string] $Program, [string[]] $Arguments) {
    if ($WhatIf) {
        $summary.Add("PLAN  $Name ($Directory) $Program $Arguments")
        return
    }
    # Prefer the Windows batch shim even where npm.ps1 cannot run.
    if ($Program -eq 'npm' -and (Get-Command npm.cmd -CommandType Application -ErrorAction SilentlyContinue)) {
        $Program = 'npm.cmd'
    }
    Write-Host "`n--- $Name ---"
    $timer = [Diagnostics.Stopwatch]::StartNew()
    $failures = New-Object 'System.Collections.Generic.List[string]'
    $code = 1
    Push-Location -LiteralPath $Directory
    try {
        # Windows PowerShell wraps native stderr in ErrorRecords. Keep streaming it
        # and judge the command by its exit code, even when it emits warnings.
        $ErrorActionPreference = 'Continue'
        & $Program @Arguments 2>&1 | ForEach-Object {
            $line = [string] $_
            Write-Host $line
            $line = $line -replace '\x1b\[[0-9;]*m', ''
            if ($failures.Count -lt 3 -and $line -cmatch '^\s*(?:not ok \d+ - |[\u2716\u2717] |FAIL\s+|\d+ - (?=.*\((?:Failed|Timeout|Not Run|SEGFAULT)\))|FAILED: )(.+)$') {
                $detail = $Matches[1].Trim()
                if ($detail -notin $failures) { $failures.Add($detail) }
            }
        }
        $code = $LASTEXITCODE
    } catch {
        $failures.Add($_.Exception.Message)
    } finally {
        Pop-Location
        $timer.Stop()
    }
    $status = 'PASS'
    $reason = ''
    if ($code -ne 0) {
        $script:failed = $true
        $status = 'FAIL'
        $reason = " (exit $code)"
        if ($failures.Count) { $reason += ' ' + ($failures -join ' | ') }
    }
    $summary.Add(('{0} {1,8:N1}s  {2}{3}' -f $status, $timer.Elapsed.TotalSeconds, $Name, $reason))
}

function Add-ReleaseHints {
    $base = 'origin/main'
    git rev-parse --verify --quiet refs/remotes/origin/main *> $null
    if ($LASTEXITCODE -ne 0) { $base = 'main' }
    $paths = @(git -c core.quotePath=false diff --no-renames --name-only "$base...$commit" -- CMakeLists.txt CE/core CE/plugin-probe CE/web/src tools)
    if ($LASTEXITCODE -ne 0) { throw "Cannot compare with $base. Fetch main and retry." }
    $summary.Add("Release checks against $base (manual):")
    $rules = [ordered]@{
        'Handler export' = '^(CE/(plugin-probe/|core/scripting/src/NativeHandler)|CE/web/src/.*/[^/]*export[^/]*$|tools/scripts/(nativeHandlers/|(?:lib/)?[^/]*export[^/]*$))'
        'Installer' = '^CMakeLists\.txt$|^tools/(installer/|scripts/package-(installer|hostage)\.ps1$)'
        'Blender' = '^tools/blender/'
    }
    $found = $false
    foreach ($rule in $rules.GetEnumerator()) {
        $hits = @($paths -match $rule.Value)
        if ($hits.Count) {
            $summary.Add("  $($rule.Key) - " + ($hits -join ', '))
            $found = $true
        }
    }
    if (!$found) { $summary.Add('  No matching paths.') }
}

Push-Location -LiteralPath $root
try {
    Get-Command git -CommandType Application -ErrorAction Stop | Out-Null
    if (!$WhatIf) {
        if (!(Get-Command cl.exe -CommandType Application -ErrorAction SilentlyContinue)) {
            throw 'Open a Visual Studio x64 Developer shell first. Without cl.exe on PATH, Ninja can select MinGW instead of MSVC. A previous configure may have pinned MinGW in build/native. See CLAUDE.md before retrying.'
        }
        foreach ($tool in 'node','npm','cmake','ctest') {
            Get-Command $tool -CommandType Application -ErrorAction Stop | Out-Null
        }
    }
    $head = git rev-parse --verify HEAD
    if ($LASTEXITCODE -ne 0) { throw 'Cannot identify the checkout.' }
    if (!$Branch) {
        $Branch = git branch --show-current
        if (!$Branch) { $Branch = $head.Substring(0, 12) }
    }
    $commit = git rev-parse --verify --end-of-options "$Branch^{commit}"
    if ($LASTEXITCODE -ne 0) { throw "Unknown branch: $Branch" }
    if ($commit -ne $head -and ($parts -ne 'release-hint')) {
        throw "Check out $Branch first. Home checks never switch branches."
    }
    $summary.Add("Home checks - $Branch ($commit) - $(Get-Date -Format s)")
    if ('web' -in $parts) {
        Invoke-HomeStep 'Web dependencies' $web npm @('ci')
        Invoke-HomeStep 'Web tests' $web npm @('run','test:all')
        Invoke-HomeStep 'Web build' $web npm @('run','build')
        Invoke-HomeStep 'INFOrmant page build' $web npm @('run','build:informant')
    }
    if ('cxx' -in $parts) {
        Invoke-HomeStep 'C++ configure' $root cmake @('--preset','native')
        Invoke-HomeStep 'C++ build' $root cmake @('--build','build/native','--config','Release')
        Invoke-HomeStep 'C++ tests' $root ctest @('--test-dir','build/native','-C','Release','--output-on-failure','-j','8','--no-tests=error')
    }
    if ('browser' -in $parts) {
        Invoke-HomeStep 'Browser' $web npm @('run','test:browser','--','--changed')
    }
    if ('behavior' -in $parts) {
        Invoke-HomeStep 'Component behavior' $web npm @('run','test:component-behavior')
    }
    if ('release-hint' -in $parts) {
        try { Add-ReleaseHints } catch {
            $script:failed = $true
            $summary.Add("FAIL Release checks unknown - $_")
        }
    }
    $summary | Write-Output
    if (!$WhatIf) {
        $safe = $Branch -replace '[^a-zA-Z0-9._-]', '-'
        $file = "home-checks-$safe-$(Get-Date -Format yyyyMMdd-HHmmss).txt"
        $summary | Set-Content -LiteralPath $file -Encoding UTF8
    }
} finally {
    Pop-Location
}
if ($script:failed) { exit 1 }
exit 0
