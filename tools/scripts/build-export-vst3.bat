@echo off
REM Build a self-contained CONspirePlayerVST VST3 (dev-mode OFF, web bundled, value layer ON).
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 ( echo vcvars failed & exit /b 1 )
cmake -S "C:\dev\Projects\CONspire" -B "C:\dev\Projects\CONspire\build\native" -DCONSPIRE_DEV_MODE=OFF
if errorlevel 1 ( echo configure failed & exit /b 1 )
cmake --build "C:\dev\Projects\CONspire\build\native" --target CONspirePlayerVST_VST3 --config Release
if errorlevel 1 ( echo build failed & exit /b 1 )
echo ===EXPORT_BUILD_OK===
