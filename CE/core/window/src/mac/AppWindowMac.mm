// cw::AppWindow on macOS: an NSWindow. Positions are given from the top left of the main screen, as
// on the other systems, and turned into AppKit's, which count up from the bottom.

#import <AppKit/AppKit.h>

#include "cw/AppWindow.h"
#include "cw/WebView.h"
#include "ObjC.h"

#include <algorithm>


@interface CW_CLASS(CwWindowDelegate) : NSObject <NSWindowDelegate>
{
@public
    cw::AppWindow* owner;
}
@end

@implementation CW_CLASS(CwWindowDelegate)
- (BOOL) windowShouldClose: (NSWindow*) sender
{
    (void) sender;
    // Only asked: the window stays until the program destroys it.
    if (owner != nullptr && owner->onCloseRequested)
        owner->onCloseRequested();
    return NO;
}

- (void) windowDidResize: (NSNotification*) notification
{
    NSWindow* window = notification.object;
    if (owner != nullptr && owner->onResized)
    {
        const NSRect inside = [window contentRectForFrameRect: window.frame];
        owner->onResized (static_cast<int> (inside.size.width), static_cast<int> (inside.size.height));
    }
}
@end

namespace cw
{

namespace
{
constexpr NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable
                                    | NSWindowStyleMaskResizable;

CGFloat mainScreenHeight()
{
    NSArray<NSScreen*>* screens = [NSScreen screens];
    return screens.count > 0 ? screens[0].frame.size.height : 0;
}
} // namespace

struct AppWindow::Impl
{
    NSWindow* window = nil;
    CW_CLASS(CwWindowDelegate)* delegate = nil;
    NSView* content = nil;
};

AppWindow::AppWindow (Bounds bounds) : impl (std::make_unique<Impl>())
{
    [NSApplication sharedApplication];
    impl->window = [[NSWindow alloc] initWithContentRect: NSMakeRect (0, 0, std::max (1, bounds.width), std::max (1, bounds.height))
                                               styleMask: style
                                                 backing: NSBackingStoreBuffered
                                                   defer: NO];
    impl->window.releasedWhenClosed = NO;
    impl->delegate = [CW_CLASS(CwWindowDelegate) new];
    impl->delegate->owner = this;
    impl->window.delegate = impl->delegate;
    setBounds (bounds);
}

AppWindow::~AppWindow()
{
    impl->delegate->owner = nullptr;
    impl->window.delegate = nil;
    if (impl->content != nil && impl->window.contentView == impl->content)
        impl->window.contentView = [NSView new];   // the content belongs to whoever made it
    [impl->window orderOut: nil];
    [impl->window close];
    impl->window = nil;
}

// macOS lets no process show a window inside another's.
AppWindow::AppWindow (Bounds bounds, ForAnotherWindow) : AppWindow (bounds) {}
bool AppWindow::embedIn (std::int64_t, int, int) { return false; }
void AppWindow::resizeEmbedded (int, int) {}
void AppWindow::leaveParent() { setVisible (false); }

void AppWindow::setTitle (const std::string& title)
{
    impl->window.title = [NSString stringWithUTF8String: title.c_str()] ?: @"";
}

void AppWindow::setBounds (Bounds bounds)
{
    NSRect frame = [impl->window frameRectForContentRect: NSMakeRect (0, 0, std::max (1, bounds.width), std::max (1, bounds.height))];
    frame.origin.x = bounds.x;
    frame.origin.y = mainScreenHeight() - bounds.y - frame.size.height;
    [impl->window setFrame: frame display: YES];
}

Bounds AppWindow::getBounds() const
{
    const NSRect frame = impl->window.frame;
    const NSRect inside = [impl->window contentRectForFrameRect: frame];
    return { static_cast<int> (frame.origin.x), static_cast<int> (mainScreenHeight() - frame.origin.y - frame.size.height),
             static_cast<int> (inside.size.width), static_cast<int> (inside.size.height) };
}

void AppWindow::setContentSize (int width, int height)
{
    // Keep the top left corner where it is: AppKit keeps the bottom left.
    const auto b = getBounds();
    setBounds ({ b.x, b.y, width, height });
}

void AppWindow::setMinimumSize (int width, int height)
{
    impl->window.contentMinSize = NSMakeSize (width, height);
}

void AppWindow::setResizable (bool resizable)
{
    impl->window.styleMask = resizable ? (impl->window.styleMask | NSWindowStyleMaskResizable)
                                       : (impl->window.styleMask & ~NSWindowStyleMaskResizable);
}

void AppWindow::setVisible (bool visible)
{
    if (visible)
        [impl->window makeKeyAndOrderFront: nil];
    else
        [impl->window orderOut: nil];
}

bool AppWindow::isVisible() const { return impl->window.visible; }

void AppWindow::centre() { [impl->window center]; }

Bounds AppWindow::workArea() const
{
    NSScreen* screen = impl->window.screen != nil ? impl->window.screen : [NSScreen mainScreen];
    if (screen == nil)
        return {};
    const NSRect area = screen.visibleFrame;
    return { static_cast<int> (area.origin.x), static_cast<int> (mainScreenHeight() - area.origin.y - area.size.height),
             static_cast<int> (area.size.width), static_cast<int> (area.size.height) };
}

AppWindow::FrameSize AppWindow::frameSize() const
{
    const NSRect frame = [impl->window frameRectForContentRect: NSMakeRect (0, 0, 0, 0)];
    return { static_cast<int> (frame.size.width), static_cast<int> (frame.size.height) };
}

void AppWindow::toFront()
{
    [NSApp activateIgnoringOtherApps: YES];
    [impl->window makeKeyAndOrderFront: nil];
}

void AppWindow::setContent (WebView& view) { setContent (view.nativeHandle()); }

void AppWindow::setContent (void* nativeView)
{
    NSView* view = (__bridge NSView*) nativeView;
    impl->content = view;
    if (view == nil)
        return;
    [view removeFromSuperview];
    impl->window.contentView = view;
    [impl->window makeFirstResponder: view];
}

void* AppWindow::nativeHandle() const { return (__bridge void*) impl->window; }

std::int64_t AppWindow::embeddingHandle() const
{
    return static_cast<std::int64_t> (reinterpret_cast<std::intptr_t> ((__bridge void*) impl->window.contentView));
}

} // namespace cw
