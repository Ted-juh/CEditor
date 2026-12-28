#pragma once

// The catalogue's one module for every Audio Unit (macOS). An Audio Unit is a component the system
// has registered, not a file of its own in a plug-in folder, so the scan asks the system for all of
// them at once (HoSTagePluginScanner --scan AudioUnit:system, worker/AuHost.cpp) and the catalogue
// keeps them under this name. It is not a path, and no path is ever spelt like it.

namespace conspire::host
{
inline constexpr const char* audioUnitModule = "AudioUnit:system";
}
