// MessageLoopMac.mm — the Cocoa part of the worker's message loop on macOS (Objective-C++, ARC).
//
// A plug-in's Cocoa view draws, takes clicks and runs its timers only while the main thread's
// events are handled and its run loop turns. MessageLoop::runFor (MessageLoop.cpp) calls this once
// a turn, on that thread. Until a window has been shown there is no application, and only the run
// loop is turned (what the system's own audio and component services post there).

#import <AppKit/AppKit.h>
#include <CoreFoundation/CoreFoundation.h>

namespace conspire::host::worker
{

void turnCocoaEvents()
{
    @autoreleasepool
    {
        for (int i = 0; i < 16; ++i)
            if (CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0, true) != kCFRunLoopRunHandledSource)
                break;
        if (NSApp == nil)
            return;
        for (int i = 0; i < 64; ++i)
        {
            NSEvent* event = [NSApp nextEventMatchingMask: NSEventMaskAny
                                                untilDate: [NSDate distantPast]
                                                   inMode: NSDefaultRunLoopMode
                                                  dequeue: YES];
            if (event == nil)
                break;
            [NSApp sendEvent: event];
        }
        [NSApp updateWindows];
    }
}

} // namespace conspire::host::worker
