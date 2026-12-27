#pragma once

// Mac-only bridge. Vendor code and native event handling remain in the worker.
// AppKit captures the vendor view locally; Core Animation transports its rendered
// layer to the host without screen-recording permission or a second visible window.
#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#include <dlfcn.h>
#include <objc/runtime.h>
#include <functional>

@interface NSObject (HostageRemoteLayerAPI)
+ (id)contextWithCGSConnection:(unsigned)connection options:(NSDictionary*)options;
- (unsigned)contextId;
- (void)setContextId:(unsigned)value;
- (void)setLayer:(CALayer*)layer;
- (void)invalidate;
@end

namespace conspire::host::macEditor
{
// Some vendor frameworks reject synthetic events unless their window is the
// frontmost native window at that point. In the worker only, virtualise that
// query for its remotely hosted window. Real vendor popups retain precedence.
inline NSWindow* remoteWindow = nil;
inline NSInteger (*originalWindowAtPoint) (id, SEL, NSPoint, NSInteger) = nullptr;
inline NSInteger remoteWindowAtPoint (id object, SEL selector, NSPoint point, NSInteger below)
{
    const auto actual = originalWindowAtPoint (object, selector, point, below);
    if (remoteWindow != nil && below == 0 && NSPointInRect (point, remoteWindow.frame)
        && [NSApp windowWithWindowNumber:actual] == nil)
        return remoteWindow.windowNumber;
    return actual;
}
inline void installWorkerEventRouting()
{
    if (originalWindowAtPoint != nullptr) return;
    auto query = class_getClassMethod ([NSWindow class], @selector(windowNumberAtPoint:belowWindowWithWindowNumber:));
    originalWindowAtPoint = reinterpret_cast<decltype(originalWindowAtPoint)> (method_getImplementation (query));
    method_setImplementation (query, reinterpret_cast<IMP> (remoteWindowAtPoint));
}
inline bool supported()
{
    return [NSClassFromString (@"CAContext") respondsToSelector:@selector(contextWithCGSConnection:options:)]
        && class_getProperty (NSClassFromString (@"CAContext"), "contextId") != nullptr
        && class_getProperty (NSClassFromString (@"CAContext"), "layer") != nullptr
        && [NSClassFromString (@"CALayerHost") instancesRespondToSelector:@selector(setContextId:)]
        && class_getClassMethod ([NSWindow class], @selector(windowNumberAtPoint:belowWindowWithWindowNumber:)) != nullptr
        && dlsym (RTLD_DEFAULT, "CGSMainConnectionID") != nullptr;
}

class Publisher final : private juce::Timer
{
public:
    ~Publisher() override { stop(); }
    unsigned contextId() const { return context != nil ? [context contextId] : 0; }
    unsigned start (void* nativeView)
    {
        stop();
        if (! supported() || nativeView == nullptr) return 0;
        view = [(NSView*) nativeView retain];
        installWorkerEventRouting();
        remoteWindow = view.window;
        auto connection = reinterpret_cast<unsigned(*)()> (dlsym (RTLD_DEFAULT, "CGSMainConnectionID"));
        context = [[NSClassFromString (@"CAContext") contextWithCGSConnection:connection() options:@{}] retain];
        layer = [[CALayer alloc] init];
        layer.opaque = YES;
        layer.backgroundColor = NSColor.blackColor.CGColor;
        [context setLayer:layer];
        // Keep AppKit's native view hierarchy alive but never display the worker's
        // window. Pop-up panels remain vendor-owned and use the real screen origin.
        view.window.alphaValue = 0;
        view.window.ignoresMouseEvents = YES;
        capture();
        startTimerHz (30);
        return [context contextId];
    }
    void stop()
    {
        stopTimer();
        remoteWindow = nil;
        if (context != nil) {
            [context setLayer:nil];
            if ([context respondsToSelector:@selector(invalidate)]) [context invalidate];
            [context release];
        }
        context = nil;
        [layer release]; layer = nil;
        [bitmap release]; bitmap = nil;
        [view release]; view = nil;
    }
    // Message-thread only: use the complete vendor bitmap, never the host's
    // clipped sidebar or other windows on the desktop. Keep IPC images small.
    juce::MemoryBlock thumbnail()
    {
        @autoreleasepool {
            if (bitmap == nil || bitmap.CGImage == nil) return {};
            const double scale = juce::jmin (1.0, 256.0 / juce::jmax (bitmap.pixelsWide, bitmap.pixelsHigh));
            const int width = juce::jmax (1, (int) (bitmap.pixelsWide * scale));
            const int height = juce::jmax (1, (int) (bitmap.pixelsHigh * scale));
            auto* small = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
                pixelsWide:width pixelsHigh:height bitsPerSample:8 samplesPerPixel:4
                hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
            if (small == nil) return {};
            [NSGraphicsContext saveGraphicsState];
            [NSGraphicsContext setCurrentContext:[NSGraphicsContext graphicsContextWithBitmapImageRep:small]];
            auto* source = [[NSImage alloc] initWithCGImage:bitmap.CGImage size:NSZeroSize];
            [source drawInRect:NSMakeRect (0, 0, width, height) fromRect:NSZeroRect
                    operation:NSCompositingOperationCopy fraction:1.0];
            [source release];
            [NSGraphicsContext restoreGraphicsState];
            auto* data = [small representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
            juce::MemoryBlock result (data.bytes, data.length);
            [small release];
            return result;
        }
    }

    void input (const juce::var& message)
    {
        if (view == nil || view.window == nil) return;
        auto* window = view.window;
        const auto kind = message.getProperty ("kind", "").toString();
        const double x = message.getProperty ("x", 0.0), y = message.getProperty ("y", 0.0);
        const double sx = message.getProperty ("screenX", 0.0), sy = message.getProperty ("screenY", 0.0);
        // Host screen coordinates are top-down. Cocoa screen coordinates are bottom-up.
        const double screenTop = NSMaxY ([[NSScreen screens] firstObject].frame);
        [window setFrameOrigin:NSMakePoint (sx, screenTop - sy - view.bounds.size.height)];
        const NSPoint local = NSMakePoint (x, view.isFlipped ? y : view.bounds.size.height - y);
        const NSPoint location = [view convertPoint:local toView:nil];
        const auto flags = (NSEventModifierFlags) (juce::int64) message.getProperty ("flags", 0);
        NSEvent* event = nil;
        if (kind == "keyDown" || kind == "keyUp")
        {
            const auto text = message.getProperty ("text", "").toString();
            NSString* characters = [NSString stringWithUTF8String:text.toRawUTF8()];
            event = [NSEvent keyEventWithType:kind == "keyDown" ? NSEventTypeKeyDown : NSEventTypeKeyUp
                location:location modifierFlags:flags timestamp:NSProcessInfo.processInfo.systemUptime
                windowNumber:window.windowNumber context:nil characters:characters
                charactersIgnoringModifiers:characters isARepeat:(bool) message.getProperty ("repeat", false)
                keyCode:(unsigned short) (int) message.getProperty ("keyCode", 0)];
        }
        else
        {
            const bool right = (bool) message.getProperty ("right", false);
            NSEventType type = NSEventTypeMouseMoved;
            if (kind == "down") type = right ? NSEventTypeRightMouseDown : NSEventTypeLeftMouseDown;
            else if (kind == "up") type = right ? NSEventTypeRightMouseUp : NSEventTypeLeftMouseUp;
            else if (kind == "drag") type = right ? NSEventTypeRightMouseDragged : NSEventTypeLeftMouseDragged;
            if (kind == "wheel")
            {
                auto cg = CGEventCreateScrollWheelEvent (nullptr, kCGScrollEventUnitPixel, 2,
                    (int) (double) message.getProperty ("dy", 0.0), (int) (double) message.getProperty ("dx", 0.0));
                CGEventSetIntegerValueField (cg, kCGMouseEventWindowUnderMousePointer, window.windowNumber);
                CGEventSetIntegerValueField (cg, kCGMouseEventWindowUnderMousePointerThatCanHandleThisEvent, window.windowNumber);
                CGEventSetLocation (cg, CGPointMake (sx + x, sy + y));
                CGEventSetFlags (cg, (CGEventFlags) flags);
                event = [NSEvent eventWithCGEvent:cg];
                CFRelease (cg);
            }
            else event = [NSEvent mouseEventWithType:type location:location modifierFlags:flags
                timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber context:nil
                eventNumber:0 clickCount:(int) message.getProperty ("clicks", 1) pressure:kind == "up" ? 0 : 1];
            if (kind == "down")
            {
                [NSApp activateIgnoringOtherApps:YES];
                [window makeKeyWindow];
                [window makeFirstResponder:[view hitTest:local]];
            }
        }
        // Enqueue rather than call mouseDown synchronously: vendor tracking loops
        // must be able to receive subsequent drag/up events without blocking IPC.
        if (event != nil) [NSApp postEvent:event atStart:NO];
    }
private:
    void timerCallback() override { capture(); }
    void capture()
    {
        @autoreleasepool {
            if (view == nil || layer == nil) return;
            const NSRect bounds = view.bounds;
            if (bounds.size.width < 1 || bounds.size.height < 1 || bounds.size.width > 8192 || bounds.size.height > 8192) return;
            if (bitmap == nil || size.width != bounds.size.width || size.height != bounds.size.height)
            {
                [bitmap release];
                bitmap = [[view bitmapImageRepForCachingDisplayInRect:bounds] retain];
                size = bounds.size;
            }
            if (bitmap == nil) return;
            [view cacheDisplayInRect:bounds toBitmapImageRep:bitmap];
            [CATransaction begin]; [CATransaction setDisableActions:YES];
            layer.frame = CGRectMake (0, 0, size.width, size.height);
            layer.contents = (id) bitmap.CGImage;
            [CATransaction commit];
        }
    }
    NSView* view = nil;
    id context = nil;
    CALayer* layer = nil;
    NSBitmapImageRep* bitmap = nil;
    NSSize size {};
};
}

#ifdef HOSTAGE_MAC_REMOTE_HOST
@interface HostageRemoteEditorView : NSView
{
@public
    std::function<void(const juce::var&)> forward;
    id keyMonitor;
    NSPoint contentOffset;
}
@end
@implementation HostageRemoteEditorView
- (id)initWithFrame:(NSRect)rect
{
    if ((self = [super initWithFrame:rect]))
    {
        void* pointer = self;
        keyMonitor = [[NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown | NSEventMaskKeyUp
            handler:^NSEvent*(NSEvent* event) {
                HostageRemoteEditorView* target = (HostageRemoteEditorView*) pointer;
                if (target.window != nil && ! target.isHiddenOrHasHiddenAncestor
                    && target.window.firstResponder == target
                    && event.window == target.window
                    && ! ((event.modifierFlags & NSEventModifierFlagCommand) && event.keyCode == 12))
                {
                    [target forwardEvent:event kind:event.type == NSEventTypeKeyDown ? "keyDown" : "keyUp"];
                    return nil;
                }
                return event;
            }] retain];
    }
    return self;
}
- (void)dealloc
{
    if (keyMonitor != nil) { [NSEvent removeMonitor:keyMonitor]; [keyMonitor release]; }
    [super dealloc];
}
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)event { return YES; }
- (void)forwardEvent:(NSEvent*)event kind:(const char*)kind
{
    if (!forward) return;
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    NSPoint origin = [self.window convertPointToScreen:[self convertPoint:NSMakePoint(0,0) toView:nil]];
    auto* o = new juce::DynamicObject();
    o->setProperty ("kind", kind);
    o->setProperty ("x", p.x + contentOffset.x); o->setProperty ("y", p.y + contentOffset.y);
    o->setProperty ("screenX", origin.x - contentOffset.x);
    o->setProperty ("screenY", NSMaxY ([[NSScreen screens] firstObject].frame) - origin.y - contentOffset.y);
    o->setProperty ("flags", (juce::int64) event.modifierFlags);
    const bool key = event.type == NSEventTypeKeyDown || event.type == NSEventTypeKeyUp;
    if (key) {
        o->setProperty ("text", juce::String::fromUTF8 (event.characters.UTF8String));
        o->setProperty ("keyCode", (int) event.keyCode);
        o->setProperty ("repeat", (bool) event.isARepeat);
    } else if (event.type == NSEventTypeScrollWheel) {
        o->setProperty ("dx", event.scrollingDeltaX); o->setProperty ("dy", event.scrollingDeltaY);
    } else {
        o->setProperty ("right", event.buttonNumber == 1);
        o->setProperty ("clicks", (int) event.clickCount);
    }
    forward (juce::var (o));
}
- (void)mouseDown:(NSEvent*)e { [self.window makeFirstResponder:self]; [self forwardEvent:e kind:"down"]; }
- (void)mouseUp:(NSEvent*)e { [self forwardEvent:e kind:"up"]; }
- (void)mouseDragged:(NSEvent*)e { [self forwardEvent:e kind:"drag"]; }
- (void)rightMouseDown:(NSEvent*)e { [self forwardEvent:e kind:"down"]; }
- (void)rightMouseUp:(NSEvent*)e { [self forwardEvent:e kind:"up"]; }
- (void)rightMouseDragged:(NSEvent*)e { [self forwardEvent:e kind:"drag"]; }
- (void)scrollWheel:(NSEvent*)e { [self forwardEvent:e kind:"wheel"]; }
- (void)keyDown:(NSEvent*)e { [self forwardEvent:e kind:"keyDown"]; }
- (void)keyUp:(NSEvent*)e { [self forwardEvent:e kind:"keyUp"]; }
@end
#endif
