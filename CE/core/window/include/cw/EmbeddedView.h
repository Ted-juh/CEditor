// cw/EmbeddedView.h — a web view inside a window someone else owns: a plug-in's editor in its host's
// window. The other owner of cw's two (cw/AppWindow.h is the first).
//
// It borrows. The parent window is the host's, and so is the loop: an EmbeddedView never calls
// cw::initialise, run or stop, never posts to cw's loop, and needs no cw timer. Everything it does
// happens inside the host's own calls (attach, show, the host's timer) on the host's UI thread,
// and the page's calls arrive there too, from the browser's events the host's loop delivers.
// On Linux a host may not run GLib's loop at all: pump() then runs GTK's pending events, called
// from a timer the host gives (CLAP's timer-support).
//
// attach() may be called again, with the same parent or another, without a detach or a hide first:
// some VST3 hosts do that. The view moves to the new parent.
//
// Linux embeds through XEmbed (a GtkPlug in the host's X11 window), so it needs an X11 display:
// preferX11() asks GTK for one (XWayland on a Wayland desktop) when GTK has not started yet.
//
// UI thread only.

#pragma once

#include "cw/WebView.h"

#include <cstdint>
#include <memory>

namespace cw
{

class EmbeddedView
{
public:
    explicit EmbeddedView (WebView::Options options);
    ~EmbeddedView();

    EmbeddedView (const EmbeddedView&) = delete;
    EmbeddedView& operator= (const EmbeddedView&) = delete;

    WebView& view() { return *webView; }
    bool loadedOK() const { return webView != nullptr && webView->loadedOK(); }

    // Puts the view into `parent`: an HWND on Windows, an X11 window id on Linux, an NSView* on
    // macOS, sized `width` by `height`. False when it cannot go there. The sizes here and in
    // setSize are what a plug-in host gives: pixels on Windows, the X window's pixels on Linux
    // (whatever GTK's scale; on Linux the view then follows the parent's size), and on macOS it
    // fills the parent. For gtkWidget() on Linux, setSize is in GTK's logical units.
    bool attach (std::uintptr_t parent, int width, int height);
    void detach();
    bool isAttached() const;

    bool setVisible (bool visible);
    void setSize (int width, int height);

    // Linux, for a host whose own interface is GTK (an LV2 GTK UI) and wants a widget instead of
    // giving a parent: a GtkWidget holding the view. Elsewhere: nullptr.
    void* gtkWidget();

    // The native window the view is in once attached: the HWND, the GtkPlug (or the gtkWidget()),
    // the NSView. nullptr before.
    void* nativeHandle() const;

    // Linux: the X11 window id of the GtkPlug the view is in, once attached; 0 elsewhere.
    std::uint64_t x11Window() const;

    // Linux: runs GTK's pending events when no loop is running them on this thread (the host's
    // loop is not GLib's). Does nothing where the host runs GLib, and on other systems.
    void pump();

    // Linux: GTK on X11, before GTK has opened a display (a host that already has one keeps it,
    // and attach() then refuses a display that is not X11). Elsewhere it does nothing.
    static void preferX11();

    struct Holder;

private:
    std::unique_ptr<WebView> webView;
    std::unique_ptr<Holder> holder;
};

} // namespace cw
