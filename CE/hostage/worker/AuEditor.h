#pragma once

// AuEditor — an Audio Unit's view for the worker's editor window (macOS; AuEditor.mm, Cocoa).
//
// The unit's own Cocoa view when it names one (kAudioUnitProperty_CocoaUI: a bundle and a factory
// class, asked uiViewForAudioUnit:withSize:), and otherwise Apple's generic view of its parameters
// (CoreAudioKit's AUGenericView), so every unit has something to show. attach() takes an NSView,
// as a VST3 or CLAP editor's does on macOS: the worker's frame's content view (EditorFrameMac.mm).

#include "HostedPlugin.h"

#include <AudioToolbox/AudioToolbox.h>

namespace conspire::host::worker
{

/** Message thread. Nothing when not even the generic view could be made. */
std::unique_ptr<HostedEditor> createAuEditor (AudioUnit unit, std::function<void (int, int)> resized);

} // namespace conspire::host::worker
