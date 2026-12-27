#pragma once

// Included only by the standalone shell's Objective-C++ translation unit.
#if JUCE_MAC
#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>

@interface HostageDockWebContainer : NSView
@property NSRect dockRect;
@end
@implementation HostageDockWebContainer
- (BOOL)isFlipped { return YES; }
- (NSView*)hitTest:(NSPoint)point
{
    if (NSPointInRect ([self convertPoint:point fromView:self.superview], self.dockRect))
        return nil;
    return [super hitTest:point];
}
@end

namespace conspire::host
{
inline NSView* findDockWebView (juce::Component& component)
{
    if (auto* native = dynamic_cast<juce::NSViewComponent*> (&component))
        return (NSView*) native->getView();
    for (auto* child : component.getChildren())
        if (auto* view = findDockWebView (*child))
            return view;
    return nil;
}

inline void clipWebViewForDock (juce::WebBrowserComponent& browser, juce::Rectangle<int> dock)
{
    auto* view = findDockWebView (browser);
    if (view == nil || view.superview == nil) return;
    HostageDockWebContainer* container;
    if ([view.superview isKindOfClass:[HostageDockWebContainer class]])
        container = (HostageDockWebContainer*) view.superview;
    else
    {
        auto* parent = view.superview;
        container = [[HostageDockWebContainer alloc] initWithFrame:parent.bounds];
        [parent addSubview:container positioned:NSWindowBelow relativeTo:view];
        [view retain];
        [view removeFromSuperview];
        [container addSubview:view];
        [view release];
        [container release];
    }
    container.frame = container.superview.bounds;
    auto origin = view.frame.origin;
    const auto hole = NSMakeRect (origin.x + dock.getX(), origin.y + dock.getY(), dock.getWidth(), dock.getHeight());
    container.dockRect = hole;
    container.wantsLayer = YES;
    auto* mask = [CAShapeLayer layer];
    auto path = CGPathCreateMutable();
    CGPathAddRect (path, nullptr, NSRectToCGRect (container.bounds));
    if (! dock.isEmpty()) CGPathAddRect (path, nullptr, NSRectToCGRect (hole));
    mask.path = path;
    mask.fillRule = kCAFillRuleEvenOdd;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    container.layer.mask = mask;
    [CATransaction commit];
    CGPathRelease (path);
}
}
#endif
