#pragma once
#include <juce_core/juce_core.h>

#if JUCE_MAC
namespace conspire::ctrl49
{
// Keep private display/control messages out of the rack's automatically enabled playing inputs.
bool isCtrl49MacControlInput (const juce::String& identifier);
}
#endif
