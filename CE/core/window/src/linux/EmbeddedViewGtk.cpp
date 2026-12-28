// cw::EmbeddedView on Linux: the web view in a GtkPlug inside the host's X11 window, or in a GtkBox
// for a host whose interface is GTK. GTK runs on its own connection to the X server, so what it
// does is flushed before the host goes on (the host may remove its window next).
//
// Two kinds of parent. A GtkSocket (XEmbed) maps the plug and gives it its size itself. A plain X11
// window, which is what most hosts give (Bitwig, REAPER), does neither: left to itself the plug
// stays unmapped and the web view in it is never given a size (1 x 1, nothing painted). So the plug
// maps itself when shown, takes the size it is given (attach, setSize), and follows the parent's
// own size: it listens for the parent's ConfigureNotify and resizes to it.
//
// Units. In an X11 parent the sizes are the X window's pixels: what attach and setSize are given
// (a VST3 or CLAP host on X11 gives the plug-in physical pixels) and what ConfigureNotify reports.
// GTK sizes a window in logical units, which are pixels divided by its scale (GDK_SCALE, 2 on a
// HiDPI screen), so the plug divides; sizing it by the pixels would make it twice the parent at
// scale 2, and clipped. For gtkWidget(), whose host is GTK, setSize is in GTK's logical units.

#include "cw/EmbeddedView.h"

#include <gtk/gtk.h>
#include <gtk/gtkx.h>
#include <gdk/gdkx.h>
#include <X11/Xlib.h>

#include <algorithm>

namespace cw
{

struct EmbeddedView::Holder
{
    GtkWidget* container = nullptr;   // a GtkPlug, or the GtkBox of gtkWidget()
    bool isPlug = false;
    int width = -1, height = -1;      // X pixels for a plug, logical units for the box
    GdkWindow* parent = nullptr;      // the host's window, while a plug is in it

    // The plug's own X window, and that size given to it: GTK then allocates the view. A size
    // that does not divide by the scale rounds up, so the view covers the parent.
    void resizePlug()
    {
        if (! isPlug || width <= 0 || height <= 0)
            return;
        const int scale = std::max (1, gtk_widget_get_scale_factor (container));
        const int logicalWidth = (width + scale - 1) / scale, logicalHeight = (height + scale - 1) / scale;
        gtk_widget_set_size_request (container, logicalWidth, logicalHeight);
        if (auto* window = gtk_widget_get_window (container))
            gdk_window_resize (window, logicalWidth, logicalHeight);
    }

    static void scaleChanged (GObject*, GParamSpec*, gpointer data) { static_cast<Holder*> (data)->resizePlug(); }

    // The host resized its window: so does the plug.
    static GdkFilterReturn parentEvent (GdkXEvent* native, GdkEvent*, gpointer data)
    {
        auto* self = static_cast<Holder*> (data);
        const auto* event = static_cast<const XEvent*> (native);
        if (event->type == ConfigureNotify && self->parent != nullptr
            && event->xconfigure.window == gdk_x11_window_get_xid (self->parent)
            && (event->xconfigure.width != self->width || event->xconfigure.height != self->height))
        {
            self->width = event->xconfigure.width;
            self->height = event->xconfigure.height;
            self->resizePlug();
        }
        return GDK_FILTER_CONTINUE;
    }

    void stopFollowing()
    {
        if (parent == nullptr)
            return;
        gdk_window_remove_filter (parent, parentEvent, this);
        g_object_unref (parent);
        parent = nullptr;
    }

    // Takes the view out of the container, and lets the container go.
    void release (GtkWidget* view)
    {
        stopFollowing();
        if (container == nullptr)
            return;
        if (view != nullptr && gtk_widget_get_parent (view) == container)
            gtk_container_remove (GTK_CONTAINER (container), view);   // the WebView keeps its own reference
        gtk_widget_destroy (container);
        g_object_unref (container);
        container = nullptr;
        isPlug = false;
    }
};

void EmbeddedView::preferX11()
{
    if (gdk_display_get_default() == nullptr)
        gdk_set_allowed_backends ("x11");
}

EmbeddedView::EmbeddedView (WebView::Options options) : holder (std::make_unique<Holder>())
{
    // The view embeds through GtkPlug, which needs X11. When the host has not started GTK, the
    // web view below does, and on Wayland it would pick Wayland and the editor could never attach.
    preferX11();
    webView = std::make_unique<WebView> (std::move (options));
}

EmbeddedView::~EmbeddedView()
{
    holder->stopFollowing();
    auto* container = holder->container;
    webView.reset();   // takes the view out of the container itself
    if (container != nullptr)
    {
        gtk_widget_destroy (container);
        g_object_unref (container);
        if (auto* display = gdk_display_get_default())
            gdk_display_sync (display);
    }
}

bool EmbeddedView::attach (std::uintptr_t parent, int width, int height)
{
    auto* view = static_cast<GtkWidget*> (webView ? webView->nativeHandle() : nullptr);
    auto* display = gdk_display_get_default();
    if (parent == 0 || view == nullptr || display == nullptr || ! GDK_IS_X11_DISPLAY (display))
        return false;
    holder->release (view);   // again, into a new parent: the old plug goes
    auto* plug = gtk_plug_new (static_cast<::Window> (parent));
    if (plug == nullptr)
        return false;
    g_object_ref_sink (plug);
    holder->container = plug;
    holder->isPlug = true;
    gtk_container_add (GTK_CONTAINER (plug), view);
    gtk_widget_realize (plug);
    setSize (width, height);
    g_signal_connect (plug, "notify::scale-factor", G_CALLBACK (Holder::scaleChanged), holder.get());

    // Follow the parent's size. Selecting StructureNotify on another client's window is allowed;
    // for a parent of GTK's own in this process this finds its existing GdkWindow.
    if (auto* parentWindow = gdk_x11_window_foreign_new_for_display (GDK_X11_DISPLAY (display), static_cast<::Window> (parent)))
    {
        holder->parent = parentWindow;   // the reference foreign_new gives
        gdk_window_set_events (parentWindow, static_cast<GdkEventMask> (gdk_window_get_events (parentWindow) | GDK_STRUCTURE_MASK));
        gdk_window_add_filter (parentWindow, Holder::parentEvent, holder.get());
    }
    return true;
}

void EmbeddedView::detach()
{
    holder->release (static_cast<GtkWidget*> (webView ? webView->nativeHandle() : nullptr));
    if (auto* display = gdk_display_get_default())
        gdk_display_sync (display);
}

bool EmbeddedView::isAttached() const { return holder->container != nullptr; }

bool EmbeddedView::setVisible (bool visible)
{
    auto* container = holder->container;
    if (container == nullptr)
        return false;
    if (visible)
    {
        gtk_widget_show_all (container);
        // A plain parent never maps the plug (a GtkSocket would, and mapping it here as well does
        // no harm there): map it, at its size.
        if (holder->isPlug)
            if (auto* window = gtk_widget_get_window (container))
            {
                holder->resizePlug();
                gdk_window_show (window);
            }
    }
    else
        gtk_widget_hide (container);
    // Flush GTK's own connection before the host can remove its X11 parent.
    gdk_display_sync (gtk_widget_get_display (container));
    return true;
}

void EmbeddedView::setSize (int width, int height)
{
    holder->width = width > 0 ? width : -1;
    holder->height = height > 0 ? height : -1;
    if (holder->container == nullptr)
        return;
    if (holder->isPlug)
        holder->resizePlug();
    else
        gtk_widget_set_size_request (holder->container, holder->width, holder->height);
}

void* EmbeddedView::gtkWidget()
{
    auto* view = static_cast<GtkWidget*> (webView ? webView->nativeHandle() : nullptr);
    if (view == nullptr)
        return nullptr;
    holder->release (view);
    auto* box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
    g_object_ref_sink (box);
    holder->container = box;
    gtk_widget_set_size_request (box, holder->width, holder->height);
    gtk_box_pack_start (GTK_BOX (box), view, TRUE, TRUE, 0);
    return box;
}

void* EmbeddedView::nativeHandle() const { return holder->container; }

std::uint64_t EmbeddedView::x11Window() const
{
    return holder->container != nullptr && holder->isPlug ? static_cast<std::uint64_t> (gtk_plug_get_id (GTK_PLUG (holder->container))) : 0;
}

void EmbeddedView::pump()
{
    // Only when nothing is running GLib's loop here: a host that does already delivers GTK's events.
    if (g_main_depth() == 0)
        for (int i = 0; i < 12 && g_main_context_iteration (nullptr, FALSE); ++i) {}
}

} // namespace cw
