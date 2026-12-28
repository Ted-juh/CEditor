// AuEditor.mm — an Audio Unit's view, in Objective-C++ (Cocoa). macOS only; compiled with ARC.
//
// A unit names its Cocoa view in kAudioUnitProperty_CocoaUI: the bundle that holds it and the
// class of a factory there. The factory class is loaded from the bundle, made, and asked
// uiViewForAudioUnit:withSize: (the AUCocoaUIBase protocol). A unit with no view of its own (most
// of Apple's, the DLS synth among them) is shown in CoreAudioKit's AUGenericView instead: its
// parameters as sliders and menus. Either view goes into the NSView the worker's frame hands to
// attach(), as a VST3 or a CLAP view does on macOS.

#import <AppKit/AppKit.h>
#import <AudioUnit/AUCocoaUIView.h>
#import <CoreAudioKit/CoreAudioKit.h>

#include "AuEditor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace conspire::host::worker
{
namespace
{
/** The unit's own view, or nil. Every string and URL the property hands over is the host's to
    release, whichever way it goes. */
NSView* ownViewOf (AudioUnit unit)
{
    UInt32 size = 0;
    Boolean writable = false;
    if (AudioUnitGetPropertyInfo (unit, kAudioUnitProperty_CocoaUI, kAudioUnitScope_Global, 0, &size, &writable) != noErr
        || size < sizeof (AudioUnitCocoaViewInfo))
        return nil;
    std::vector<std::uint8_t> storage (size, 0);
    auto* info = reinterpret_cast<AudioUnitCocoaViewInfo*> (storage.data());
    if (AudioUnitGetProperty (unit, kAudioUnitProperty_CocoaUI, kAudioUnitScope_Global, 0, info, &size) != noErr)
        return nil;
    const auto classes = (size - sizeof (CFURLRef)) / sizeof (CFStringRef);
    CFStringRef* const names = info->mCocoaAUViewClass;

    NSView* view = nil;
    if (info->mCocoaAUViewBundleLocation != nullptr && classes > 0 && names[0] != nullptr)
    {
        NSBundle* bundle = [NSBundle bundleWithURL: (__bridge NSURL*) info->mCocoaAUViewBundleLocation];
        Class factoryClass = bundle != nil ? [bundle classNamed: (__bridge NSString*) names[0]] : nil;
        if (factoryClass != nil
            && [factoryClass conformsToProtocol: @protocol (AUCocoaUIBase)]
            && [factoryClass instancesRespondToSelector: @selector (uiViewForAudioUnit:withSize:)])
        {
            id<AUCocoaUIBase> factory = [[factoryClass alloc] init];
            view = [factory uiViewForAudioUnit: unit withSize: NSZeroSize];
        }
        else
        {
            std::fprintf (stderr, "[au] the unit's view class could not be loaded from its bundle\n");
        }
    }
    if (info->mCocoaAUViewBundleLocation != nullptr) CFRelease (info->mCocoaAUViewBundleLocation);
    for (std::size_t i = 0; i < classes; ++i)
        if (names[i] != nullptr) CFRelease (names[i]);
    return view;
}

NSView* genericViewOf (AudioUnit unit)
{
    AUGenericView* view = [[AUGenericView alloc] initWithAudioUnit: unit
                                                      displayFlags: (AUGenericViewDisplayFlags) (AUViewTitleDisplayFlag
                                                                        | AUViewPropertiesDisplayFlag | AUViewParametersDisplayFlag)];
    [view setShowsExpertParameters: YES];
    return view;
}

class AuEditor final : public HostedEditor
{
public:
    AuEditor (NSView* viewToShow, std::function<void (int, int)> resizedToUse)
        : view (viewToShow), resized (std::move (resizedToUse))
    {
        // The view resizing itself (a unit's own button that opens a panel, the generic view's
        // disclosure triangles) takes the frame with it.
        [view setPostsFrameChangedNotifications: YES];
        auto* const owner = this;
        observer = [[NSNotificationCenter defaultCenter] addObserverForName: NSViewFrameDidChangeNotification
                                                                     object: view
                                                                      queue: nil
                                                                 usingBlock: ^(NSNotification*) { owner->viewResized(); }];
    }

    void viewResized()
    {
        if (! resized) return;
        int w = 0, h = 0;
        size (w, h);
        resized (w, h);
    }

    ~AuEditor() override
    {
        @autoreleasepool
        {
            [[NSNotificationCenter defaultCenter] removeObserver: observer];
            observer = nil;
            [view removeFromSuperview];
            view = nil;
        }
    }

    bool attach (std::uintptr_t parent) override
    {
        @autoreleasepool
        {
            NSView* parentView = (__bridge NSView*) reinterpret_cast<void*> (parent);
            if (parentView == nil || view == nil)
                return false;
            [view setFrameOrigin: NSZeroPoint];
            [parentView addSubview: view];
            return true;
        }
    }

    void size (int& width, int& height) override
    {
        const NSSize area = view != nil ? [view frame].size : NSZeroSize;
        width = area.width >= 1 ? std::clamp ((int) std::lround (area.width), 1, 8192) : 400;
        height = area.height >= 1 ? std::clamp ((int) std::lround (area.height), 1, 8192) : 300;
    }

private:
    NSView* view = nil;
    id observer = nil;
    std::function<void (int, int)> resized;
};
}

std::unique_ptr<HostedEditor> createAuEditor (AudioUnit unit, std::function<void (int, int)> resized)
{
    @autoreleasepool
    {
        NSView* view = ownViewOf (unit);
        if (view == nil)
            view = genericViewOf (unit);
        if (view == nil)
            return {};
        return std::make_unique<AuEditor> (view, std::move (resized));
    }
}

} // namespace conspire::host::worker
