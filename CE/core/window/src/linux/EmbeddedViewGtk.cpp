// cw::EmbeddedView on Linux: the web view in a GtkPlug inside the host's X11 window (XEmbed), or in
// a GtkBox for a host whose interface is GTK. GTK runs on its own connection to the X server, so
// what it does is flushed before the host goes on (the host may remove its window next).

#include "cw/EmbeddedView.h"

#include <gtk/gtk.h>
#include <gtk/gtkx.h>
#include <gdk/gdkx.h>

namespace cw
{

struct EmbeddedView::Holder
{
    GtkWidget* container = nullptr;   // a GtkPlug, or the GtkBox of gtkWidget()
    bool isPlug = false;
    int width = -1, height = -1;

    // Takes the view out of the container, and lets the container go.
    void release (GtkWidget* view)
    {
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
    setSize (width, height);
    gtk_container_add (GTK_CONTAINER (plug), view);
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
        gtk_widget_show_all (container);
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
    if (holder->container != nullptr)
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
