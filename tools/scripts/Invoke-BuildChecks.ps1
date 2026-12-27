# Dot-sourced by package-installer.ps1, after Invoke-Logged.ps1. The checks build-conspire.cmd asks
# about before it builds (package-installer.ps1 -Checks):
#
#   None   no checks: the build as it always was.
#   Quick  the node suite with the script-export validation (CI's web-tests job), before the native
#          build, and the C++ tests, after it, from the tree the installer build has just compiled
#          (CI's windows job runs the same ctest).
#   All    Quick, and between them the browser checks and the component harness (CI's browser-checks
#          and component-behavior jobs). The browser checks run as CI runs them, with --changed: the
#          first run here runs every one and records it, later runs only those something they read
#          has changed for (browser-checks/.state, gitignored).
#
# A part that fails does not stop the parts after it, so one run names every failure; then the build
# stops before anything is packaged, since an installer from code that fails its checks is not one to
# install.

function Get-BuildCheckParts([string]$Checks) {
    switch ($Checks) {
        "Quick" { return @(@{ Name = "node tests (test:all)"; Command = "npm run test:all" }) }
        "All" {
            return @(
                @{ Name = "node tests (test:all)"; Command = "npm run test:all" },
                @{ Name = "browser checks (test:browser --changed)"; Command = "npm run test:browser -- --changed" },
                @{ Name = "component checks (test:component-behavior)"; Command = "npm run test:component-behavior" }
            )
        }
        default { return @() }
    }
}

function Write-BuildCheckSummary([object[]]$Results) {
    Write-Host ""
    foreach ($result in $Results) {
        $mark = if ($result.Passed) { "passed" } else { "FAILED" }
        Write-Host ("  {0,-6} {1} ({2:N1} min)" -f $mark, $result.Name, $result.Minutes)
    }
    Write-Host ""
}

function Invoke-WebChecks([string]$WebRoot, [string]$Checks) {
    $parts = @(Get-BuildCheckParts $Checks)
    if ($parts.Count -eq 0) {
        return
    }

    $results = @()
    Push-Location $WebRoot
    try {
        foreach ($part in $parts) {
            Write-Host ""
            Write-Host "=== Checks: $($part.Name) ==="
            $started = Get-Date
            Invoke-Logged $part.Command
            $results += @{ Name = $part.Name; Passed = ($LASTEXITCODE -eq 0); Minutes = ((Get-Date) - $started).TotalMinutes }
        }
    }
    finally {
        Pop-Location
    }

    Write-BuildCheckSummary $results
    $failed = @($results | Where-Object { -not $_.Passed } | ForEach-Object { $_.Name })
    if ($failed.Count -gt 0) {
        throw "Checks failed: $($failed -join ', '). Stopped before the native build; the output above says what failed."
    }
}

function Invoke-NativeChecks([string]$BuildDir, [string]$Vcvars, [string]$Configuration, [string]$Checks) {
    if (@(Get-BuildCheckParts $Checks).Count -eq 0) {
        return
    }

    Write-Host ""
    Write-Host "=== Checks: C++ tests (ctest) ==="
    $started = Get-Date
    Invoke-Logged "`"$Vcvars`" && ctest --test-dir `"$BuildDir`" -C $Configuration --output-on-failure -j 8"
    $passed = ($LASTEXITCODE -eq 0)
    Write-BuildCheckSummary @(@{ Name = "C++ tests (ctest)"; Passed = $passed; Minutes = ((Get-Date) - $started).TotalMinutes })
    if (-not $passed) {
        throw "Checks failed: C++ tests (ctest). The app was built but not packaged; the output above says which test failed."
    }
}
