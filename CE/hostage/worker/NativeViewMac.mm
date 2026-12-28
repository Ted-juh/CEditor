// NativeViewMac.mm — NativeView.h on macOS, in Objective-C++ (Cocoa, ARC). The view is an NSView,
// and the parent is the worker's frame's content view (EditorFrameMac.mm).

#import <AppKit/AppKit.h>

#include "NativeView.h"

#include <algorithm>
#include <cmath>

namespace conspire::host::worker::nativeView
{
namespace
{
NSView* viewOf (std::uintptr_t handle) { return (__bridge NSView*) reinterpret_cast<void*> (handle); }
}

bool size (std::uintptr_t view, int& width, int& height)
{
    if (view == 0) return false;
    @autoreleasepool
    {
        const NSRect frame = [viewOf (view) frame];
        width = (int) std::lround (frame.size.width);
        height = (int) std::lround (frame.size.height);
    }
    return true;
}

void embed (std::uintptr_t view, std::uintptr_t parent)
{
    if (view == 0 || parent == 0 || view == parent) return;
    @autoreleasepool
    {
        NSView* child = viewOf (view);
        NSView* frame = viewOf (parent);
        if ([child superview] == frame) return;
        [child removeFromSuperview];
        [frame addSubview: child];
        // The frame's content view is not flipped: the top left is at the frame's height.
        [child setFrameOrigin: NSMakePoint (0, std::max (0.0, [frame bounds].size.height - [child frame].size.height))];
        [child setHidden: NO];
    }
}

void resize (std::uintptr_t view, int width, int height)
{
    if (view == 0) return;
    @autoreleasepool
    {
        [viewOf (view) setFrameSize: NSMakeSize (std::max (1, width), std::max (1, height))];
    }
}

} // namespace conspire::host::worker::nativeView
