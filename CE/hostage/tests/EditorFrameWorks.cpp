// The worker's editor frame tells a size it did not ask for from one it did (X11). The user's
// drags and HoSTage's sizing reach onResized, each one; a size the frame set itself does not, and
// leaves nothing behind that would swallow a later drag. It is sized here from a second X
// connection, as the window manager and HoSTage size it. Without a display it says so and passes.
#include "EditorFrame.h"
#include "MessageLoop.h"

#include <X11/Xlib.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

using namespace conspire::host::worker;

namespace
{
int failures = 0;
void check (bool condition, const std::string& what)
{
    std::printf ("%s  %s\n", condition ? "ok  " : "FAIL", what.c_str());
    if (! condition) ++failures;
}

std::string sizes (const std::vector<std::pair<int, int>>& list)
{
    std::string text;
    for (const auto& [w, h] : list) text += (text.empty() ? "" : ", ") + std::to_string (w) + "x" + std::to_string (h);
    return text.empty() ? "none" : text;
}
}

int main()
{
    if (std::getenv ("DISPLAY") == nullptr || MessageLoop::instance().display() == nullptr)
    {
        std::printf ("skip  no X display\n");
        return 0;
    }
    auto* other = XOpenDisplay (nullptr);
    if (other == nullptr)
    {
        std::printf ("skip  no second X connection\n");
        return 0;
    }
    auto* own = MessageLoop::instance().display();

    EditorFrame frame;
    check (frame.create (0, 320, 240, "EditorFrameWorks"), "a frame of its own is made, 320x240");
    // A window manager enforces the fixed-size hints set by setSize otherwise.
    frame.setResizable (true);
    std::vector<std::pair<int, int>> heard;
    frame.onResized = [&heard] (int w, int h) { heard.emplace_back (w, h); };
    const auto settle = [&]
    {
        XSync (other, False);
        XSync (own, False);
        for (int i = 0; i < 20; ++i) MessageLoop::instance().runFor (1);
    };
    const auto sizeFromOutside = [&] (int w, int h)
    {
        XResizeWindow (other, static_cast<Window> (frame.handle()), static_cast<unsigned> (w), static_cast<unsigned> (h));
        settle();
    };
    settle();

    // GtkPlug leaves mapping to its XEmbed host, even after gtk_widget_show_all.
    const auto info = XInternAtom (other, "_XEMBED_INFO", False);
    const auto child = [&] (unsigned long flags)
    {
        const auto id = XCreateSimpleWindow (other, frame.handle(), 0, 0, 40, 40, 0, 0, 0);
        const unsigned long data[] { 1, flags };
        XChangeProperty (other, id, info, info, 32, PropModeReplace,
                         reinterpret_cast<const unsigned char*> (data), 2);
        return id;
    };
    const auto shown = child (1);
    const auto hidden = child (0);
    settle();
    frame.setVisible (true);
    settle();
    XWindowAttributes attributes {};
    check (XGetWindowAttributes (other, shown, &attributes) && attributes.map_state != IsUnmapped,
           "frame maps a plug requesting XEMBED_MAPPED");
    check (XGetWindowAttributes (other, hidden, &attributes) && attributes.map_state == IsUnmapped,
           "frame leaves a hidden plug alone");
    XDestroyWindow (other, shown);
    XDestroyWindow (other, hidden);
    settle();

    // The size it has already, set as build() does when attaching left it unchanged: X sends no
    // event for it, so nothing may wait for one.
    frame.setSize (320, 240);
    settle();
    sizeFromOutside (640, 240);
    sizeFromOutside (320, 240);
    check (heard == std::vector<std::pair<int, int>> { { 640, 240 }, { 320, 240 } },
           "sized from outside to 640x240 and back, after setting the size it had: both heard (" + sizes (heard) + ")");

    // A size it set itself is not heard; one from outside after it is.
    heard.clear();
    frame.setSize (400, 300);
    settle();
    sizeFromOutside (500, 300);
    check (heard == std::vector<std::pair<int, int>> { { 500, 300 } },
           "its own 400x300 not heard, then 500x300 from outside heard (" + sizes (heard) + ")");

    // Set twice to the same new size before X answers: one event, and still nothing left behind.
    heard.clear();
    frame.setSize (450, 250);
    frame.setSize (450, 250);
    settle();
    sizeFromOutside (300, 200);
    sizeFromOutside (450, 250);
    check (heard == std::vector<std::pair<int, int>> { { 300, 200 }, { 450, 250 } },
           "set to 450x250 twice, then sized from outside to 300x200 and back: both heard (" + sizes (heard) + ")");

    frame.destroy();
    XCloseDisplay (other);
    std::printf ("%s\n", failures == 0 ? "all passed" : "FAILED");
    return failures == 0 ? 0 : 1;
}
