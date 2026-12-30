// cw::WebView on macOS: WKWebView, written from WebKit's documentation.
//
// The program's pages are served at cw://app/ by a WKURLSchemeHandler that asks
// Options::fetchResource. The page sends with window.webkit.messageHandlers.cw.postMessage(text),
// a WKScriptMessageHandler on the view's own WKUserContentController, which also holds the init
// scripts. WKWebView is ready when the constructor returns.

#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>

#include "../WebViewImpl.h"
#include "ObjC.h"

#include <cstdio>

namespace cw { struct MacView; }

// The view itself: a WKWebView that takes the first click when asked to, keeps its context menu
// to itself when the developer tools are off, and handles the clipboard keys when no Edit menu
// does (inside a plug-in, the host's menus are not ours).
@interface CW_CLASS(CwWebView) : WKWebView
{
@public
    BOOL acceptsFirstClick;
    BOOL contextMenu;
    BOOL clipboardKeys;
}
@end

@implementation CW_CLASS(CwWebView)
- (BOOL) acceptsFirstMouse: (NSEvent*) event
{
    (void) event;
    return acceptsFirstClick;
}

- (void) willOpenMenu: (NSMenu*) menu withEvent: (NSEvent*) event
{
    if (! contextMenu)
        [menu removeAllItems];
    else
        [super willOpenMenu: menu withEvent: event];
}

- (BOOL) performKeyEquivalent: (NSEvent*) event
{
    if (clipboardKeys && event.type == NSEventTypeKeyDown)
    {
        const auto modifiers = event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask;
        NSString* key = event.charactersIgnoringModifiers.lowercaseString;
        SEL action = nil;
        if (modifiers == NSEventModifierFlagCommand)
        {
            if ([key isEqualToString: @"c"]) action = @selector (copy:);
            else if ([key isEqualToString: @"v"]) action = @selector (paste:);
            else if ([key isEqualToString: @"x"]) action = @selector (cut:);
            else if ([key isEqualToString: @"a"]) action = @selector (selectAll:);
            else if ([key isEqualToString: @"z"]) action = @selector (undo:);
        }
        else if (modifiers == (NSEventModifierFlagCommand | NSEventModifierFlagShift) && [key isEqualToString: @"z"])
            action = @selector (redo:);
        if (action != nil && [NSApp sendAction: action to: nil from: self])
            return YES;
    }
    return [super performKeyEquivalent: event];
}
@end

// The page's messages, its address checks and the program's pages. It holds the C++ view weakly:
// the view clears `view` before it goes.
@interface CW_CLASS(CwWebViewEvents) : NSObject <WKScriptMessageHandler, WKNavigationDelegate, WKURLSchemeHandler, WKDownloadDelegate>
{
@public
    cw::MacView* view;
}
@end

namespace cw
{

namespace
{
NSString* const scheme = @"cw";

NSString* text (const std::string& s) { return [NSString stringWithUTF8String: s.c_str()] ?: @""; }
std::string text (NSString* s) { return s != nil ? std::string (s.UTF8String) : std::string(); }

// What evaluateJavaScript gives back, as a cv::Value.
cv::Value valueOf (id result)
{
    if (result == nil || result == [NSNull null])
        return {};
    if ([result isKindOfClass: [NSString class]])
        return cv::Value (text ((NSString*) result));
    if ([result isKindOfClass: [NSNumber class]])
    {
        NSNumber* number = result;
        if (CFGetTypeID ((__bridge CFTypeRef) number) == CFBooleanGetTypeID())
            return cv::Value (number.boolValue ? true : false);
        const double d = number.doubleValue;
        if (d == static_cast<double> (static_cast<long long> (d)) && d > -9.0e15 && d < 9.0e15)
            return cv::Value (static_cast<long long> (d));
        return cv::Value (d);
    }
    if ([result isKindOfClass: [NSArray class]])
    {
        cv::Array list;
        for (id entry in (NSArray*) result)
            list.push_back (valueOf (entry));
        return cv::Value (std::move (list));
    }
    if ([result isKindOfClass: [NSDictionary class]])
    {
        cv::Object object;
        NSDictionary* dictionary = result;
        for (id key in dictionary)
            object.set (text ([key description]), valueOf (dictionary[key]));
        return cv::Value (std::move (object));
    }
    return {};
}
} // namespace

struct MacView final : WebView::Impl
{
    CW_CLASS(CwWebView)* web = nil;
    CW_CLASS(CwWebViewEvents)* events = nil;

    MacView (WebView& o, WebView::Options opts) : Impl (o, std::move (opts))
    {
        events = [CW_CLASS(CwWebViewEvents) new];
        events->view = this;

        WKWebViewConfiguration* configuration = [WKWebViewConfiguration new];
        [configuration.userContentController addScriptMessageHandler: events name: @"cw"];
        [configuration setURLSchemeHandler: events forURLScheme: scheme];
        if (options.developerTools)
            [configuration.preferences setValue: @YES forKey: @"developerExtrasEnabled"];

        web = [[CW_CLASS(CwWebView) alloc] initWithFrame: NSMakeRect (0, 0, 640, 480) configuration: configuration];
        web->acceptsFirstClick = options.acceptsFirstClick ? YES : NO;
        web->contextMenu = options.developerTools ? YES : NO;
        web->clipboardKeys = options.clipboardShortcuts ? YES : NO;
        web.navigationDelegate = events;
        web.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
       #if defined (__MAC_OS_X_VERSION_MAX_ALLOWED) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 130300
        if (@available (macOS 13.3, *))
            web.inspectable = options.developerTools ? YES : NO;
       #endif

        addScript (bootstrapScript ("window.webkit.messageHandlers.cw.postMessage(text)"));
        created = true;
    }

    ~MacView() override
    {
        *alive = false;
        events->view = nullptr;
        [web.configuration.userContentController removeScriptMessageHandlerForName: @"cw"];
        web.navigationDelegate = nil;
        [web stopLoading];
        [web removeFromSuperview];
        web = nil;
        events = nil;
    }

    void navigateTo (const std::string& url) override
    {
        if (NSURL* address = [NSURL URLWithString: text (url)])
            [web loadRequest: [NSURLRequest requestWithURL: address]];
    }

    void showHTML (const std::string& html) override
    {
        [web loadHTMLString: text (html) baseURL: options.fetchResource ? [NSURL URLWithString: text (home())] : nil];
    }

    void addScript (const std::string& script) override
    {
        WKUserScript* userScript = [[WKUserScript alloc] initWithSource: text (script)
                                                          injectionTime: WKUserScriptInjectionTimeAtDocumentStart
                                                       forMainFrameOnly: YES];
        [web.configuration.userContentController addUserScript: userScript];
    }

    void run (const std::string& script, WebView::ResultCallback done) override
    {
        if (! done)
        {
            [web evaluateJavaScript: text (script) completionHandler: nil];
            return;
        }
        auto token = alive;
        auto callback = std::make_shared<WebView::ResultCallback> (std::move (done));
        [web evaluateJavaScript: text (script) completionHandler: ^(id result, NSError* error) {
            if (! *token)
                return;
            if (error != nil)
                (*callback) ({}, text (error.localizedDescription));
            else
                (*callback) (valueOf (result), {});
        }];
    }

    void zoom (double factor) override
    {
        if (@available (macOS 11.0, *))
            web.pageZoom = factor;
        else
            web.magnification = factor;
    }

    void* handle() const override { return (__bridge void*) web; }
    std::string home() const override { return "cw://app/"; }

    bool allows (const std::string& url)
    {
        if (! options.allowNavigation || alwaysAllowed (home(), url))
            return true;
        return options.allowNavigation (url);
    }

    void serve (id<WKURLSchemeTask> task)
    {
        NSURL* address = task.request.URL;
        const auto path = pathUnder (home(), text (address.absoluteString));
        std::optional<Resource> found;
        if (! path.empty() && options.fetchResource)
            found = options.fetchResource (path);
        if (! found)
        {
            NSHTTPURLResponse* missing = [[NSHTTPURLResponse alloc] initWithURL: address statusCode: 404 HTTPVersion: @"HTTP/1.1"
                                                                   headerFields: @{ @"Content-Length": @"0" }];
            [task didReceiveResponse: missing];
            [task didFinish];
            return;
        }
        NSDictionary* headers = @{ @"Content-Type": text (mimeTypeOrDefault (found->mimeType)),
                                   @"Content-Length": [NSString stringWithFormat: @"%zu", found->data.size()],
                                   @"Access-Control-Allow-Origin": @"*" };
        NSHTTPURLResponse* response = [[NSHTTPURLResponse alloc] initWithURL: address statusCode: 200 HTTPVersion: @"HTTP/1.1"
                                                                headerFields: headers];
        [task didReceiveResponse: response];
        [task didReceiveData: [NSData dataWithBytes: found->data.data() length: found->data.size()]];
        [task didFinish];
    }
};

} // namespace cw

@implementation CW_CLASS(CwWebViewEvents)
- (void) userContentController: (WKUserContentController*) controller didReceiveScriptMessage: (WKScriptMessage*) message
{
    (void) controller;
    if (view != nullptr && [message.body isKindOfClass: [NSString class]])
        view->receive (std::string (((NSString*) message.body).UTF8String));
}

- (void) webView: (WKWebView*) webView decidePolicyForNavigationAction: (WKNavigationAction*) action
                                                       decisionHandler: (void (^) (WKNavigationActionPolicy)) decide
{
    (void) webView;
    const std::string address (action.request.URL.absoluteString.UTF8String ?: "");
    // A file the page saves (a link with `download`, to a blob or data address of its own).
    // WebKit keeps nothing unless it is told to take it as a download, and then asks where.
    // Only from an address the view lets the page go to, and only while there is a view: a
    // link to anywhere else is not fetched and written to disk because it says `download`,
    // and goes on below as the link it is.
    if (@available (macOS 11.3, *))
    {
        if (action.shouldPerformDownload && view != nullptr && view->allows (address))
        {
            decide (WKNavigationActionPolicyDownload);
            return;
        }
    }
    if (action.targetFrame == nil)
    {
        // A link asking for a window of its own: the system's browser for an outside address,
        // nothing for anything else (opensInSystemBrowser says why).
        if (view != nullptr && action.request.URL != nil && cw::opensInSystemBrowser (view->home(), address))
            [[NSWorkspace sharedWorkspace] openURL: action.request.URL];
        decide (WKNavigationActionPolicyCancel);
        return;
    }
    const bool allowed = view == nullptr || view->allows (address);
    decide (allowed ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel);
}

- (void) webView: (WKWebView*) webView navigationAction: (WKNavigationAction*) action
                                      didBecomeDownload: (WKDownload*) download API_AVAILABLE (macos (11.3))
{
    (void) webView;
    (void) action;
    download.delegate = self;
}

// Into the user's Downloads folder, as the other platforms' web views do by themselves, under
// the name the page gave and never over a file that is there.
- (void) download: (WKDownload*) download decideDestinationUsingResponse: (NSURLResponse*) response
                                                       suggestedFilename: (NSString*) suggested
                                                       completionHandler: (void (^) (NSURL*)) done API_AVAILABLE (macos (11.3))
{
    (void) download;
    (void) response;
    NSFileManager* files = [NSFileManager defaultManager];
    NSURL* folder = [[files URLsForDirectory: NSDownloadsDirectory inDomains: NSUserDomainMask] firstObject];
    if (folder == nil)
        folder = [NSURL fileURLWithPath: NSHomeDirectory() isDirectory: YES];
    [files createDirectoryAtURL: folder withIntermediateDirectories: YES attributes: nil error: nil];

    NSString* name = [suggested lastPathComponent];   // a name, whatever the page sent
    if (name.length == 0 || [name isEqualToString: @"."] || [name isEqualToString: @".."])
        name = @"download";
    NSString* stem = [name stringByDeletingPathExtension];
    NSString* extension = [name pathExtension];
    NSURL* target = [folder URLByAppendingPathComponent: name];
    for (int count = 2; [files fileExistsAtPath: target.path] && count < 10000; ++count)
    {
        NSString* numbered = [NSString stringWithFormat: @"%@ %d", stem, count];
        if (extension.length > 0)
            numbered = [numbered stringByAppendingPathExtension: extension];
        target = [folder URLByAppendingPathComponent: numbered];
    }
    done ([files fileExistsAtPath: target.path] ? nil : target);   // nil cancels
}

- (void) download: (WKDownload*) download didFailWithError: (NSError*) error
                                                 resumeData: (NSData*) resumeData API_AVAILABLE (macos (11.3))
{
    (void) download;
    (void) resumeData;
    std::fprintf (stderr, "A file from the page was not saved: %s\n", error.localizedDescription.UTF8String ?: "");
}

- (void) webView: (WKWebView*) webView startURLSchemeTask: (id<WKURLSchemeTask>) task
{
    (void) webView;
    if (view != nullptr)
        view->serve (task);
    else
        [task didFailWithError: [NSError errorWithDomain: NSURLErrorDomain code: NSURLErrorCancelled userInfo: nil]];
}

- (void) webView: (WKWebView*) webView stopURLSchemeTask: (id<WKURLSchemeTask>) task
{
    (void) webView;
    (void) task;   // each request is answered whole as it starts
}
@end

namespace cw
{

WebView::WebView (Options options) : impl (std::make_unique<MacView> (*this, std::move (options)))
{
    impl->becameReady();
}

bool WebView::runtimeAvailable() { return true; }

void WebView::reportStartFailure (const std::string& program)
{
    std::fprintf (stderr, "%s could not create its web view, so it cannot show its window.\n", program.c_str());
}

} // namespace cw
