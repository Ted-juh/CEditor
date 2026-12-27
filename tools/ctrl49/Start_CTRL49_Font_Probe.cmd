@echo off
REM Font probe: lists the CTRL49's fonts (asset type 15) and writes one line in each of the
REM sixteen font indexes, so the screen shows which faces exist. Read-only: it only asks whether
REM an asset exists and draws text. Close HoSTage / CONspire, VIP and your DAW first; only one
REM program can own the screen. Ctrl+C (or closing this window) hands the keyboard back.

setlocal
set "HERE=%~dp0"
set "EXE=%HERE%..\..\build\native\Release\Ctrl49KnobTest.exe"
if not exist "%EXE%" set "EXE=%HERE%..\..\build\native\Debug\Ctrl49KnobTest.exe"

if not exist "%EXE%" (
    echo Could not find Ctrl49KnobTest.exe. Build it first:
    echo   cmake --build build/native --config Release --target Ctrl49KnobTest
    echo.
    pause
    exit /b 1
)

"%EXE%" "%HERE%CONspire_Font_Probe.lua" "%HERE%knob_strip.png"

echo.
echo (exit code %ERRORLEVEL%)
pause
