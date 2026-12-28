// cw::EmbeddedView on macOS: the WKWebView added to the host's NSView, filling it.

#import <AppKit/AppKit.h>

#include "cw/EmbeddedView.h"

namespace cw
{

struct EmbeddedView::Holder
{
    NSView* parent = nil;
};

void EmbeddedView::preferX11() {}

EmbeddedView::EmbeddedView (WebView::Options options) : holder (std::make_unique<Holder>())
{
    webView = std::make_unique<WebView> (std::move (options));
}

EmbeddedView::~EmbeddedView()
{
    webView.reset();   // takes the view out of the host's
    holder->parent = nil;
}

bool EmbeddedView::attach (std::uintptr_t parent, int width, int height)
{
    (void) width;
    (void) height;
    NSView* view = (__bridge NSView*) (webView ? webView->nativeHandle() : nullptr);
    NSView* container = (__bridge NSView*) reinterpret_cast<void*> (parent);
    if (view == nil || container == nil)
        return false;
    [view removeFromSuperview];
    view.frame = container.bounds;
    view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [container addSubview: view];
    holder->parent = container;
    return true;
}

void EmbeddedView::detach()
{
    if (NSView* view = (__bridge NSView*) (webView ? webView->nativeHandle() : nullptr))
        [view removeFromSuperview];
    holder->parent = nil;
}

bool EmbeddedView::isAttached() const { return holder->parent != nil; }

bool EmbeddedView::setVisible (bool visible)
{
    NSView* view = (__bridge NSView*) (webView ? webView->nativeHandle() : nullptr);
    if (view == nil || holder->parent == nil)
        return false;
    view.hidden = visible ? NO : YES;
    if (visible)
        [view.window makeFirstResponder: view];
    return true;
}

void EmbeddedView::setSize (int width, int height)
{
    if (NSView* view = (__bridge NSView*) (webView ? webView->nativeHandle() : nullptr))
        [view setFrameSize: NSMakeSize (width, height)];
}

void* EmbeddedView::gtkWidget() { return nullptr; }
void* EmbeddedView::nativeHandle() const { return holder->parent != nil ? webView->nativeHandle() : nullptr; }
std::uint64_t EmbeddedView::x11Window() const { return 0; }
void EmbeddedView::pump() {}

} // namespace cw
