// cw::AppWindow on Linux: a GTK 3 toplevel window.

#include "cw/AppWindow.h"
#include "cw/WebView.h"

#include <gtk/gtk.h>
#ifdef GDK_WINDOWING_X11
 #include <gdk/gdkx.h>
#endif

#include <algorithm>

namespace cw
{

struct AppWindow::Impl
{
    AppWindow& owner;
    GtkWidget* window = nullptr;
    GtkWidget* content = nullptr;
    int lastWidth = 0, lastHeight = 0;

    explicit Impl (AppWindow& o) : owner (o) {}

    static gboolean deleteEvent (GtkWidget*, GdkEvent*, gpointer data)
    {
        auto& self = *static_cast<Impl*> (data);
        if (self.owner.onCloseRequested)
            self.owner.onCloseRequested();
        return TRUE;   // the window stays until the program destroys it
    }

    static gboolean configureEvent (GtkWidget*, GdkEventConfigure* event, gpointer data)
    {
        auto& self = *static_cast<Impl*> (data);
        if (event->width != self.lastWidth || event->height != self.lastHeight)
        {
            self.lastWidth = event->width;
            self.lastHeight = event->height;
            if (self.owner.onResized)
                self.owner.onResized (event->width, event->height);
        }
        return FALSE;
    }
};

AppWindow::AppWindow (Bounds bounds) : impl (std::make_unique<Impl> (*this))
{
    gtk_init_check (nullptr, nullptr);
    impl->window = gtk_window_new (GTK_WINDOW_TOPLEVEL);
    g_object_ref_sink (impl->window);
    g_signal_connect (impl->window, "delete-event", G_CALLBACK (Impl::deleteEvent), impl.get());
    g_signal_connect (impl->window, "configure-event", G_CALLBACK (Impl::configureEvent), impl.get());
    setBounds (bounds);
}

AppWindow::~AppWindow()
{
    if (impl->window == nullptr)
        return;
    g_signal_handlers_disconnect_by_data (impl->window, impl.get());
    if (impl->content != nullptr)
    {
        // The view belongs to whoever made it: take it out before the window goes.
        if (gtk_widget_get_parent (impl->content) == impl->window)
            gtk_container_remove (GTK_CONTAINER (impl->window), impl->content);
        g_object_unref (impl->content);
    }
    gtk_widget_destroy (impl->window);
    g_object_unref (impl->window);
}

void AppWindow::setTitle (const std::string& title)
{
    gtk_window_set_title (GTK_WINDOW (impl->window), title.c_str());
}

void AppWindow::setBounds (Bounds bounds)
{
    auto* gtkWindow = GTK_WINDOW (impl->window);
    gtk_window_move (gtkWindow, bounds.x, bounds.y);
    const int width = std::max (1, bounds.width), height = std::max (1, bounds.height);
    gtk_window_set_default_size (gtkWindow, width, height);
    gtk_window_resize (gtkWindow, width, height);
}

Bounds AppWindow::getBounds() const
{
    Bounds b;
    auto* gtkWindow = GTK_WINDOW (impl->window);
    gtk_window_get_position (gtkWindow, &b.x, &b.y);
    gtk_window_get_size (gtkWindow, &b.width, &b.height);
    return b;
}

void AppWindow::setContentSize (int width, int height)
{
    gtk_window_resize (GTK_WINDOW (impl->window), std::max (1, width), std::max (1, height));
}

void AppWindow::setMinimumSize (int width, int height)
{
    GdkGeometry hints {};
    hints.min_width = width;
    hints.min_height = height;
    gtk_window_set_geometry_hints (GTK_WINDOW (impl->window), nullptr, &hints, GDK_HINT_MIN_SIZE);
}

void AppWindow::setResizable (bool resizable)
{
    gtk_window_set_resizable (GTK_WINDOW (impl->window), resizable ? TRUE : FALSE);
}

void AppWindow::setVisible (bool visible)
{
    if (visible)
        gtk_widget_show_all (impl->window);
    else
        gtk_widget_hide (impl->window);
}

bool AppWindow::isVisible() const { return gtk_widget_get_visible (impl->window) != FALSE; }

Bounds AppWindow::workArea() const
{
    auto* display = gtk_widget_get_display (impl->window);
    GdkMonitor* monitor = nullptr;
    if (auto* gdkWindow = gtk_widget_get_window (impl->window))
        monitor = gdk_display_get_monitor_at_window (display, gdkWindow);
    if (monitor == nullptr)
        monitor = gdk_display_get_primary_monitor (display);
    if (monitor == nullptr)
        monitor = gdk_display_get_monitor (display, 0);
    if (monitor == nullptr)
        return {};
    GdkRectangle area {};
    gdk_monitor_get_workarea (monitor, &area);
    return { area.x, area.y, area.width, area.height };
}

AppWindow::FrameSize AppWindow::frameSize() const
{
    auto* gdkWindow = gtk_widget_get_window (impl->window);
    if (gdkWindow == nullptr || ! gtk_widget_get_mapped (impl->window))
        return {};
    GdkRectangle frame {};
    gdk_window_get_frame_extents (gdkWindow, &frame);
    int width = 0, height = 0;
    gtk_window_get_size (GTK_WINDOW (impl->window), &width, &height);
    return { std::max (0, frame.width - width), std::max (0, frame.height - height) };
}

void AppWindow::centre()
{
    const auto area = workArea();
    if (area.width <= 0 || area.height <= 0)
        return;
    const auto b = getBounds();
    gtk_window_move (GTK_WINDOW (impl->window), area.x + (area.width - b.width) / 2, area.y + (area.height - b.height) / 2);
}

void AppWindow::toFront()
{
    gtk_window_present (GTK_WINDOW (impl->window));
}

void AppWindow::setContent (WebView& view) { setContent (view.nativeHandle()); }

void AppWindow::setContent (void* nativeView)
{
    auto* widget = static_cast<GtkWidget*> (nativeView);
    if (widget == impl->content)
        return;
    if (impl->content != nullptr)
    {
        if (gtk_widget_get_parent (impl->content) == impl->window)
            gtk_container_remove (GTK_CONTAINER (impl->window), impl->content);
        g_object_unref (impl->content);
        impl->content = nullptr;
    }
    if (widget == nullptr)
        return;
    impl->content = GTK_WIDGET (g_object_ref (widget));
    if (auto* parent = gtk_widget_get_parent (widget))
        gtk_container_remove (GTK_CONTAINER (parent), widget);
    gtk_container_add (GTK_CONTAINER (impl->window), widget);
    gtk_widget_show (widget);
}

void* AppWindow::nativeHandle() const { return impl->window; }

std::int64_t AppWindow::embeddingHandle() const
{
#ifdef GDK_WINDOWING_X11
    gtk_widget_realize (impl->window);
    auto* gdkWindow = gtk_widget_get_window (impl->window);
    if (gdkWindow == nullptr || ! GDK_IS_X11_WINDOW (gdkWindow))
        return 0;
    // Another process will look for this window on its own connection: make sure the server has it.
    gdk_display_sync (gtk_widget_get_display (impl->window));
    return static_cast<std::int64_t> (gdk_x11_window_get_xid (gdkWindow));
#else
    return 0;
#endif
}

} // namespace cw
