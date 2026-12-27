@echo off
setlocal
cd /d "%~dp0"

REM Started by double-click rather than typed in a shell? Then pause on exit so
REM the error is readable before the window closes.
set "INTERACTIVE=0"
echo %cmdcmdline% | findstr /i /c:"%~nx0" >nul 2>&1 && set "INTERACTIVE=1"

REM Which checks to run on the way: "build-conspire.cmd none|quick|all" says, and with no word it
REM asks. No answer in 30 seconds is No, so a build left to itself still builds. Quick is the node
REM tests before the native build and the C++ tests after it (a few minutes); All adds the browser
REM and component checks (up to half an hour the first time). tools\scripts\Invoke-BuildChecks.ps1
REM has the details. A failed check stops the build before anything is packaged.
REM No labels or jumps here: this file is checked out with LF line endings (.gitattributes), and
REM cmd.exe can miss a label in such a file.
set "CHECKS=%~1"
if not defined CHECKS (
    echo.
    echo Run the checks before building?
    echo   N = no checks, just build
    echo   Q = quick: the node tests and the C++ tests, a few minutes
    echo   A = all: also the browser and component checks, up to half an hour
    choice /c NQA /t 30 /d N /m "No answer in 30 seconds means N"
)
REM ERRORLEVEL n means n or more, so the highest first; 255 is choice itself failing.
if not defined CHECKS if errorlevel 255 set "CHECKS=none"
if not defined CHECKS if errorlevel 3 set "CHECKS=all"
if not defined CHECKS if errorlevel 2 set "CHECKS=quick"
if not defined CHECKS set "CHECKS=none"
set "CHECKS_KNOWN="
for %%c in (none quick all) do if /i "%CHECKS%"=="%%c" set "CHECKS_KNOWN=1"
if not defined CHECKS_KNOWN (
    echo Unknown word "%CHECKS%": use none, quick or all, or nothing to be asked.
    if "%INTERACTIVE%"=="1" pause
    exit /b 2
)
echo Checks: %CHECKS%

REM The whole session is recorded to build-conspire.log via a transcript, which
REM copies the console without touching the streams: build tools write warnings
REM to stderr, and rewiring stderr (Tee-Object + strict mode) turned the first
REM harmless warning into a fatal error. The transcript just watches.
powershell -ExecutionPolicy Bypass -Command "Start-Transcript -Path '.\build-conspire.log' -Force | Out-Null; $ec = 0; try { & '.\tools\scripts\package-installer.ps1' -Checks '%CHECKS%'; if ($LASTEXITCODE) { $ec = $LASTEXITCODE } } catch { Write-Host $_; $ec = 1 } finally { Stop-Transcript | Out-Null }; exit $ec"
set "EC=%errorlevel%"

if not "%EC%"=="0" (
    echo.
    echo *** Installer build failed. Full output: %~dp0build-conspire.log ***
    if "%INTERACTIVE%"=="1" pause
)
exit /b %EC%
