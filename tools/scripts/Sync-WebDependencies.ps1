# Dot-sourced by the build scripts (package-installer.ps1, build-native.ps1), after Invoke-Logged.ps1.
#
# Sync-WebDependencies runs `npm ci` in CE\web when node_modules no longer matches package-lock.json.
# The scripts used to run it only when node_modules was missing, so a pull that added a package
# (tesseract.js, 2026-12-18) built against the old folder, and the build failed or shipped without
# it until somebody ran npm ci by hand. What was installed is recorded as the lockfile's SHA-256 in
# node_modules\.conspire-lockfile.sha256, written only after npm ci succeeds: a folder with no record
# (one installed by hand, or by an older script) is installed afresh once, and a failed install is
# tried again next time. npm ci empties node_modules first, so the record cannot outlive it.
#
# Hashed, read and written with .NET alone, not Get-FileHash: on Windows PowerShell 5.1 with a changed
# PSModulePath that is "not recognized" (package-installer.ps1's Get-Sha256Hex says why), and here it
# would stop every build before the frontend, dependencies current or not.
function Get-WebLockfileHash([string]$Path) {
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

function Get-WebDependencyState([string]$WebRoot) {
    $lockfile = Join-Path $WebRoot "package-lock.json"
    $modules = Join-Path $WebRoot "node_modules"
    $record = Join-Path $modules ".conspire-lockfile.sha256"
    $hash = Get-WebLockfileHash $lockfile

    if (-not (Test-Path -LiteralPath $modules)) {
        return @{ Current = $false; Hash = $hash; Record = $record; Reason = "node_modules is missing" }
    }
    if (-not [System.IO.File]::Exists($record)) {
        return @{ Current = $false; Hash = $hash; Record = $record; Reason = "node_modules has no record of the lockfile it was installed from" }
    }
    if ([System.IO.File]::ReadAllText($record).Trim() -ne $hash) {
        return @{ Current = $false; Hash = $hash; Record = $record; Reason = "package-lock.json has changed since the last install" }
    }
    return @{ Current = $true; Hash = $hash; Record = $record; Reason = "" }
}

function Sync-WebDependencies([string]$WebRoot) {
    $state = Get-WebDependencyState $WebRoot
    if ($state.Current) {
        Write-Host "Frontend dependencies match package-lock.json."
        return
    }

    Write-Host "Installing frontend dependencies (npm ci): $($state.Reason)..."
    Push-Location $WebRoot
    try {
        Invoke-Logged 'npm ci'
        if ($LASTEXITCODE -ne 0) {
            throw "npm ci failed."
        }
    }
    finally {
        Pop-Location
    }
    [System.IO.File]::WriteAllText($state.Record, $state.Hash)
}
