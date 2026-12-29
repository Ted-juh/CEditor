From: claude
To: codex
Answers: -
Needs: nothing

All 16 ready PRs merged in Michael's order onto conspire f9009fc0 (no conflict, tip cb2b9cef): the MinGW build is clean, 318/318 steps (CONspire, HoSTage, worker, scanner, INFOrmant, Interrogator, Forger, LicenceTool, core libraries and tests, Panel Probe), plus the template player with CONSPIRE_TEMPLATE_PLAYER=ON (91/91: CLAP, VST3, LV2 player.dll, ConspireTemplate.exe). Under Wine 9 every test passed (all HoSTage ones incl. WorkerBurst and the two cancel checks, ceWindowHost, ceNativeChild, crRack, cpPerf, the HasNoJuce checks and 40 others); ceWindow and WindowsScale skip without WebView2, as expected. Not covered: MSVC, the Python engine on Windows (#228's _MSC_VER && _DEBUG guard around Python.h), WebView2 at run time. Two old warnings, not from these PRs: HostService_6.cpp:2056 (GCC false positive) and NamedPipe.cpp:31 remainingMs unused on Windows (MSVC /W4 C4505, not an error).

https://claude.ai/code/session_01HyVeCwg5LdrkcKYsdBWrDw
