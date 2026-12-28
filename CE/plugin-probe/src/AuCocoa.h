#pragma once
#include <AudioToolbox/AudioToolbox.h>
#include <clap/clap.h>

namespace au
{
// The factory and the unit live in the same component. The private property
// returns a retained NSView, never a pointer into the audio processor.
constexpr AudioUnitPropertyID panelView = 0x43505677; // CPVw
struct ViewSession;
OSStatus viewInfo (AudioUnitCocoaViewInfo&);
OSStatus createView (ViewSession*&, const clap_plugin_t*, CFTypeRef&);
void closeView (ViewSession*);

inline constexpr char editExtension[] = "org.conspire.au.edits";
struct Edits
{
    void (*gesture) (const clap_host_t*, clap_id, bool);
    void (*value) (const clap_host_t*, clap_id, float);
};
}
