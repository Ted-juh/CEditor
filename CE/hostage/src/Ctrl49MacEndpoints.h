#pragma once
#include <string>

#if defined (__APPLE__)
namespace conspire::ctrl49
{
// Keep private display/control messages out of the rack's automatically enabled playing inputs.
// ported: `identifier` was the old framework's MIDI device identifier. It is now what the
// program's MIDI system calls the input: a cm::LivePort handle ("<port number>\n<name>"), or the
// endpoint's CoreMIDI unique ID as text, as the old identifier was.
bool isCtrl49MacControlInput (const std::string& identifier);
}
#endif
