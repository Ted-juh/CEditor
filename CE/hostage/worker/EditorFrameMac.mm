// EditorFrameMac.mm — the live worker's editor window on macOS, in Objective-C++ (Cocoa, ARC).
//
// On Linux and Windows the frame is made a CHILD of the window HoSTage names, in HoSTage's own
// process (EditorFrame.cpp). macOS has no such thing: one process's view cannot hold another's.
// So the frame here is a window of the worker's own, titled with the plug-in's name, and its
// handle is the window's content view, an NSView, which is what a VST3 view (kPlatformTypeNSView),
// a CLAP view (CLAP_WINDOW_API_COCOA) and an Audio Unit's view (AuEditor.mm) are put inside. Given
// a parent it is shown; given none it is parked, hidden, with the view kept.
//
// The window is the user's to size when the plug-in's view can follow (setResizable): its
// delegate's windowDidResize reports the new inside size to EditorFrame::sizeChanged, which hands
// a size it did not ask for itself to onResized.
//
// The worker's message thread is its main thread, and MessageLoop turns the Cocoa events there
// (MessageLoopMac.mm). Message thread only.

#import <AppKit/AppKit.h>

#include "EditorFrame.h"

#include <algorithm>
#include <cmath>
#include <map>

/** The frame's window delegate: the window's own word that the user (or anyone) sized it. */
@interface HoSTageEditorFrameDelegate : NSObject <NSWindowDelegate>
@property (nonatomic, assign) conspire::host::worker::EditorFrame* frame;
@end

@implementation HoSTageEditorFrameDelegate
- (void) windowDidResize: (NSNotification*) notification
{
    NSWindow* window = [notification object];
    if (_frame == nullptr || window == nil) return;
    const NSSize inside = [window contentRectForFrameRect: [window frame]].size;
    _frame->sizeChanged ((int) std::lround (inside.width), (int) std::lround (inside.height));
}
@end

namespace conspire::host::worker
{
namespace
{
std::map<std::uintptr_t, NSWindow*>& windows()
{
    static std::map<std::uintptr_t, NSWindow*> all;
    return all;
}

/** Each window's delegate, kept here: a window holds its delegate weakly. */
std::map<std::uintptr_t, HoSTageEditorFrameDelegate*>& delegates()
{
    static std::map<std::uintptr_t, HoSTageEditorFrameDelegate*> all;
    return all;
}

NSWindow* windowOf (std::uintptr_t handle)
{
    const auto found = windows().find (handle);
    return found != windows().end() ? found->second : nil;
}

/** The worker becomes a Cocoa application the first time it shows a window: an accessory one,
    with no Dock icon or menu bar of its own. */
void startApplication()
{
    static bool started = false;
    if (started) return;
    started = true;
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy: NSApplicationActivationPolicyAccessory];
    [NSApp finishLaunching];
}
}

void keepWindowSystemErrorsQuiet() {}

bool EditorFrame::create (std::uintptr_t, int width, int height, const std::string& title)
{
    destroy();
    @autoreleasepool
    {
        startApplication();
        const NSRect area = NSMakeRect (0, 0, std::max (1, width), std::max (1, height));
        NSWindow* made = [[NSWindow alloc] initWithContentRect: area
                                                     styleMask: NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                                                | NSWindowStyleMaskMiniaturizable
                                                       backing: NSBackingStoreBuffered
                                                         defer: NO];
        if (made == nil)
            return false;
        [made setReleasedWhenClosed: NO];
        NSString* name = [NSString stringWithUTF8String: title.c_str()];
        [made setTitle: name != nil ? name : @"HoSTage"];
        [made center];
        window = reinterpret_cast<std::uintptr_t> ((__bridge void*) [made contentView]);
        windows()[window] = made;
        knownWidth = std::max (1, width);
        knownHeight = std::max (1, height);
        resizable = false;
        HoSTageEditorFrameDelegate* delegate = [[HoSTageEditorFrameDelegate alloc] init];
        delegate.frame = this;
        [made setDelegate: delegate];
        delegates()[window] = delegate;
        [made makeKeyAndOrderFront: nil];
        [NSApp activateIgnoringOtherApps: YES];
    }
    return true;
}

void EditorFrame::destroy()
{
    if (window == 0) return;
    @autoreleasepool
    {
        if (const auto found = delegates().find (window); found != delegates().end())
        {
            found->second.frame = nullptr;
            delegates().erase (found);
        }
        if (NSWindow* made = windowOf (window))
        {
            [made setDelegate: nil];
            [made orderOut: nil];
            [made close];
        }
        windows().erase (window);
    }
    window = 0;
}

bool EditorFrame::isValid() const { return window != 0 && windowOf (window) != nil; }

bool EditorFrame::setParent (std::uintptr_t parent)
{
    NSWindow* made = windowOf (window);
    if (made == nil) return false;
    if (parent == 0) [made orderOut: nil];
    else [made makeKeyAndOrderFront: nil];
    return true;
}

void EditorFrame::setSize (int width, int height)
{
    NSWindow* made = windowOf (window);
    if (made == nil) return;
    settingSize = true;   // its windowDidResize comes inside this call, and is ours
    [made setContentSize: NSMakeSize (std::max (1, width), std::max (1, height))];
    settingSize = false;
}

void EditorFrame::setResizable (bool canResize)
{
    resizable = canResize;
    NSWindow* made = windowOf (window);
    if (made == nil) return;
    // A resize corner and edges to drag, or none.
    const NSWindowStyleMask mask = [made styleMask];
    [made setStyleMask: canResize ? (mask | NSWindowStyleMaskResizable) : (mask & ~NSWindowStyleMaskResizable)];
}

void EditorFrame::setVisible (bool visible)
{
    NSWindow* made = windowOf (window);
    if (made == nil) return;
    if (visible) [made orderFront: nil];
    else [made orderOut: nil];
}

void EditorFrame::moveOffscreen() {}

// The window is the user's to click and type in directly; nothing is forwarded into it.
void EditorFrame::sendInput (const EditorInputEvent&) {}

} // namespace conspire::host::worker
