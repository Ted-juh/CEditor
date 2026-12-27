# Dot-sourced by the build scripts (package-installer.ps1, package-hostage.ps1, build-native.ps1).
#
# Invoke-Logged runs a command line through cmd and sends everything it prints, errors too, through
# the host. build-conspire.cmd and build-hostage.cmd record their session as a transcript, and a
# transcript keeps only what passes through the host: a tool run bare wrote straight to the console,
# so the log promised the full output and held none of the compiler's (2026-12-14: seven warnings on
# screen, none in the log). The streams are joined inside cmd, not by PowerShell, which under
# $ErrorActionPreference = "Stop" turns a tool's first line on stderr into a terminating error.
# $LASTEXITCODE is the command's, as after any native call.
function Invoke-Logged([string]$CommandLine) {
    cmd /c "($CommandLine) 2>&1" | Out-Host
}

# vcvars64.bat calls vswhere.exe by name, and where it is not on PATH every build began with
# "'vswhere.exe' is not recognized". It lives with the Visual Studio Installer.
$vsInstallerDir = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer"
if ((Test-Path (Join-Path $vsInstallerDir "vswhere.exe")) -and ($env:PATH -notlike "*$vsInstallerDir*")) {
    $env:PATH = "$env:PATH;$vsInstallerDir"
}