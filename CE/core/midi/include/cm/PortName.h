// PortName.h — how a MIDI port is remembered: by the three names a MIDI system gives it.

#pragma once

#include <string>

namespace cm
{

struct PortName
{
    bool operator== (const PortName&) const = default;
    std::string displayName;    // what the person sees
    std::string portName;       // what the MIDI system calls it
    std::string deviceName;     // the client that owns it (ALSA, CoreMIDI); empty where there is none (WinMM)
};

} // namespace cm
