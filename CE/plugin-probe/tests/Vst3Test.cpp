// Load the built Windows VST3 without a DAW. Audio and MIDI are exercised by PluginTest
// (and, on Linux, by Vst3HostTest).
#include <pluginterfaces/base/ipluginbase.h>
#include <windows.h>
#include <cstdlib>
#include <iostream>

#define CHECK(condition) do { if (!(condition)) { std::cerr << "Failed at line " << __LINE__ << ": " #condition "\n"; std::exit (1); } } while (false)

int main()
{
    auto module = LoadLibraryW (L".\\Panel Probe.vst3");
    CHECK (module);
    auto init = reinterpret_cast<bool (*)()> (GetProcAddress (module, "InitDll"));
    auto factory = reinterpret_cast<decltype (&GetPluginFactory)> (GetProcAddress (module, "GetPluginFactory"));
    auto exitDll = reinterpret_cast<bool (*)()> (GetProcAddress (module, "ExitDll"));
    CHECK (init && factory && exitDll);
    CHECK (init());
    auto* plugins = factory();
    CHECK (plugins && plugins->countClasses() > 0);
    plugins->release();
    CHECK (exitDll());
    CHECK (FreeLibrary (module));
}
