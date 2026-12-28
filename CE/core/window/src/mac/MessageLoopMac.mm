// cw::MessageLoop on macOS: NSApplication's run loop, with work posted through the main dispatch
// queue and timers as dispatch sources on it.

#import <AppKit/AppKit.h>

#include "cw/MessageLoop.h"
#include "ObjC.h"

#include <atomic>

@interface CW_CLASS(CwMenuTarget) : NSObject
- (void) quit: (id) sender;
@end

@implementation CW_CLASS(CwMenuTarget)
- (void) quit: (id) sender
{
    (void) sender;
    // Quitting asks the front window, as its close button does, so a program can ask about
    // unsaved work first. With no window there is nothing to ask.
    if (NSWindow* window = [NSApp mainWindow] ?: [NSApp keyWindow])
        [window performClose: nil];
    else
        cw::stop();
}
@end

namespace cw
{

namespace
{
std::atomic<bool> stopRequested { false };
bool running = false;
id menuTarget = nil;

using Work = std::function<void()>;

void runWork (void* context)
{
    std::unique_ptr<Work> work (static_cast<Work*> (context));
    (*work)();
}

NSMenuItem* item (NSString* title, SEL action, NSString* key, NSEventModifierFlags modifiers = NSEventModifierFlagCommand)
{
    NSMenuItem* entry = [[NSMenuItem alloc] initWithTitle: title action: action keyEquivalent: key];
    entry.keyEquivalentModifierMask = modifiers;
    return entry;
}

// The application menu (Quit) and an Edit menu: with these, the usual keys (Cmd+C, Cmd+V, Cmd+Z...)
// reach the page's text fields as they do in any Mac program.
void makeMenus()
{
    if ([NSApp mainMenu] != nil)
        return;
    menuTarget = [CW_CLASS(CwMenuTarget) new];
    NSString* name = [[NSProcessInfo processInfo] processName];

    NSMenu* bar = [NSMenu new];
    NSMenuItem* appItem = [NSMenuItem new];
    NSMenu* appMenu = [[NSMenu alloc] initWithTitle: name];
    [appMenu addItem: item ([@"Hide " stringByAppendingString: name], @selector (hide:), @"h")];
    [appMenu addItem: [NSMenuItem separatorItem]];
    NSMenuItem* quit = item ([@"Quit " stringByAppendingString: name], @selector (quit:), @"q");
    quit.target = menuTarget;
    [appMenu addItem: quit];
    appItem.submenu = appMenu;
    [bar addItem: appItem];

    NSMenuItem* editItem = [NSMenuItem new];
    NSMenu* edit = [[NSMenu alloc] initWithTitle: @"Edit"];
    [edit addItem: item (@"Undo", @selector (undo:), @"z")];
    [edit addItem: item (@"Redo", @selector (redo:), @"z", NSEventModifierFlagCommand | NSEventModifierFlagShift)];
    [edit addItem: [NSMenuItem separatorItem]];
    [edit addItem: item (@"Cut", @selector (cut:), @"x")];
    [edit addItem: item (@"Copy", @selector (copy:), @"c")];
    [edit addItem: item (@"Paste", @selector (paste:), @"v")];
    [edit addItem: item (@"Select All", @selector (selectAll:), @"a")];
    editItem.submenu = edit;
    [bar addItem: editItem];

    [NSApp setMainMenu: bar];
}
} // namespace

bool initialise()
{
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy: NSApplicationActivationPolicyRegular];
    makeMenus();
    return true;
}

void run()
{
    if (stopRequested.exchange (false))
        return;
    running = true;
    [NSApp activateIgnoringOtherApps: YES];
    [NSApp run];
    running = false;
}

void stop()
{
    post ([]
    {
        if (! running)
        {
            stopRequested = true;
            return;
        }
        [NSApp stop: nil];
        // -stop: takes effect once the loop has handled an event: give it one.
        NSEvent* wake = [NSEvent otherEventWithType: NSEventTypeApplicationDefined location: NSZeroPoint modifierFlags: 0
                                          timestamp: 0 windowNumber: 0 context: nil subtype: 0 data1: 0 data2: 0];
        [NSApp postEvent: wake atStart: YES];
    });
}

bool isMainThread() { return [NSThread isMainThread]; }

void post (std::function<void()> work)
{
    if (work)
        dispatch_async_f (dispatch_get_main_queue(), new Work (std::move (work)), runWork);
}

void after (int milliseconds, std::function<void()> work)
{
    if (work)
        dispatch_after_f (dispatch_time (DISPATCH_TIME_NOW, static_cast<int64_t> (milliseconds < 0 ? 0 : milliseconds) * NSEC_PER_MSEC),
                          dispatch_get_main_queue(), new Work (std::move (work)), runWork);
}

// ---------------------------------------------------------------------------------------------

struct Timer::State
{
    std::function<bool()> tick;
    dispatch_source_t source = nil;

    void cancel()
    {
        if (source != nil)
        {
            dispatch_source_cancel (source);
            source = nil;
        }
    }
};

Timer::Timer (int milliseconds, std::function<bool()> tick)
{
    if (! tick)
        return;
    state = std::make_shared<State>();
    state->tick = std::move (tick);
    state->source = dispatch_source_create (DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
    const auto interval = static_cast<uint64_t> (milliseconds < 1 ? 1 : milliseconds) * NSEC_PER_MSEC;
    dispatch_source_set_timer (state->source, dispatch_time (DISPATCH_TIME_NOW, static_cast<int64_t> (interval)), interval, interval / 10);
    std::weak_ptr<State> weak = state;
    dispatch_source_set_event_handler (state->source, ^{
        // A strong copy: the tick may clear, replace or destroy the Timer.
        auto ticking = weak.lock();
        if (ticking == nullptr || ticking->source == nil)
            return;
        if (! ticking->tick())
            ticking->cancel();
    });
    dispatch_resume (state->source);
}

Timer::~Timer() { clear(); }

Timer::Timer (Timer&& other) noexcept : state (std::move (other.state)) {}

Timer& Timer::operator= (Timer&& other) noexcept
{
    if (this != &other)
    {
        clear();
        state = std::move (other.state);
    }
    return *this;
}

void Timer::clear()
{
    if (state == nullptr)
        return;
    state->cancel();
    state.reset();
}

bool Timer::isRunning() const { return state != nullptr && state->source != nil; }

} // namespace cw
