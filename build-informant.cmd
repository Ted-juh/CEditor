@echo off
setlocal
cd /d "%~dp0"

REM Builds INFOrmant, the MIDI monitor (Modus Operandi plan, step 3), and runs its tests.
REM tools\scripts\build-informant.ps1 does the work and says what each step is. The program ends
REM up in build\informant\INFOrmant.exe. No labels or jumps here: this file is checked out with LF
REM line endings (.gitattributes), and cmd.exe can miss a label in such a file.

set "INTERACTIVE=0"
echo %cmdcmdline% | findstr /i /c:"%~nx0" >nul 2>&1 && set "INTERACTIVE=1"

powershell -ExecutionPolicy Bypass -Command "Start-Transcript -Path '.\build-informant.log' -Force | Out-Null; $ec = 0; try { & '.\tools\scripts\build-informant.ps1'; if ($LASTEXITCODE) { $ec = $LASTEXITCODE } } catch { Write-Host $_; $ec = 1 } finally { Stop-Transcript | Out-Null }; exit $ec"
set "EC=%errorlevel%"

if not "%EC%"=="0" (
    echo.
    echo *** INFOrmant build failed. Full output: %~dp0build-informant.log ***
)
if "%INTERACTIVE%"=="1" pause
exit /b %EC%
