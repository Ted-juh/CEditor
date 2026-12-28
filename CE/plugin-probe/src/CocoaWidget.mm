#import <AppKit/AppKit.h>

namespace probe
{
void attachCocoa (void* handle, void* parent)
{
    NSView* child = (__bridge NSView*) handle;
    NSView* container = (__bridge NSView*) parent;
    [child removeFromSuperview];
    child.frame = container.bounds;
    child.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [container addSubview:child];
}

void showCocoa (void* handle, bool visible)
{
    [(__bridge NSView*) handle setHidden:!visible];
}

void detachCocoa (void* handle)
{
    [(__bridge NSView*) handle removeFromSuperview];
}
}
