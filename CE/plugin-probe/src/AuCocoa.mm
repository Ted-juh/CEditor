#import <AppKit/AppKit.h>
#import <AudioUnit/AUCocoaUIView.h>
#include "AuCocoa.h"
#include <new>

// CMake gives each panel unique Objective-C class names. Hosts load many
// exported components into the same process and share one class registry.
@interface PanelView : NSView
@property(nonatomic, assign) const clap_plugin_t* player;
- (void)detach;
@end

@implementation PanelView
- (void)detach
{
    if (auto* p = self.player)
    {
        self.player = nullptr;
        auto* gui = static_cast<const clap_plugin_gui_t*> (p->get_extension (p, CLAP_EXT_GUI));
        gui->hide (p);
        gui->destroy (p);
    }
}
- (void)dealloc { [self detach]; }
@end

@interface PanelViewFactory : NSObject <AUCocoaUIBase>
@end

@implementation PanelViewFactory
- (unsigned)interfaceVersion { return 0; }
- (NSString*)description { return @"CONspire panel"; }
- (NSView*)uiViewForAudioUnit:(AudioUnit)unit withSize:(NSSize)size
{
    (void) size;
    CFTypeRef view = nullptr;
    UInt32 bytes = sizeof view;
    if (AudioUnitGetProperty (unit, au::panelView, kAudioUnitScope_Global, 0, &view, &bytes) != noErr)
        return nil;
    return CFBridgingRelease (view);
}
@end

namespace au
{
struct ViewSession { __weak PanelView* view; };

OSStatus viewInfo (AudioUnitCocoaViewInfo& info)
{
    Class factory = [PanelViewFactory class];
    NSURL* url = [NSBundle bundleForClass:factory].bundleURL;
    if (!url) return kAudioUnitErr_InvalidPropertyValue;
    info.mCocoaAUViewBundleLocation = (__bridge_retained CFURLRef) url;
    info.mCocoaAUViewClass[0] = (__bridge_retained CFStringRef) NSStringFromClass (factory);
    return noErr;
}

OSStatus createView (ViewSession*& session, const clap_plugin_t* p, CFTypeRef& result)
{
    if (![NSThread isMainThread] || (session && session->view))
        return kAudioUnitErr_CannotDoInCurrentContext;
    if (!session) session = new (std::nothrow) ViewSession {};
    if (!session) return memFullErr;
    auto* gui = static_cast<const clap_plugin_gui_t*> (p->get_extension (p, CLAP_EXT_GUI));
    if (!gui || !gui->create (p, CLAP_WINDOW_API_COCOA, false)) return kAudioUnitErr_FailedInitialization;
    uint32_t width = 0, height = 0;
    gui->get_size (p, &width, &height);
    PanelView* view = [[PanelView alloc] initWithFrame:NSMakeRect (0, 0, width, height)];
    clap_window_t parent {};
    parent.api = CLAP_WINDOW_API_COCOA;
    parent.cocoa = (__bridge void*) view;
    if (!view || !gui->set_parent (p, &parent) || !gui->show (p))
    {
        gui->destroy (p);
        return kAudioUnitErr_FailedInitialization;
    }
    view.player = p;
    session->view = view;
    result = (__bridge_retained CFTypeRef) view;
    return noErr;
}

void closeView (ViewSession* session)
{
    if (!session) return;
    [session->view detach];
    delete session;
}
}
