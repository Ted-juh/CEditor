// cw/AppWindow.h — a program's own top-level window, for the programs of the Modus Operandi plan
// (step 17): a GtkWindow on Linux, a Win32 window on Windows, an NSWindow on macOS.
//
// One of cw's two owners. A program that makes AppWindows owns the loop: it calls cw::initialise()
// before the first one and cw::run() after (cw/MessageLoop.h). A plug-in never makes one; its view
// lives in its host's window through cw::EmbeddedView, which borrows the host's loop instead.
//
// Sizes and positions are in the desktop's logical units: points on macOS, GTK's scaled pixels on
// Linux, and on Windows pixels at 96 dpi, scaled to the window's screen. Bounds are where the
// window's frame starts (its top left corner, title bar included) and the size inside the frame,
// on every platform, so what getBounds() gives back, setBounds() restores exactly.
//
// The close button only asks: onCloseRequested is called and the window stays until the program
// destroys the AppWindow (or hides it). That way a program can ask "save changes?" first, and read
// the window's bounds while it is still there.
//
// Main thread only.

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace cw
{

class WebView;

struct Bounds
{
    int x = 0, y = 0, width = 0, height = 0;
};

class AppWindow
{
public:
    explicit AppWindow (Bounds bounds);

    // A window to put inside another program's (embedIn): a plug-in's, whose program is a process
    // of its own behind a DAW. Until then it is out of sight. Windows and Linux (X11).
    struct ForAnotherWindow {};
    AppWindow (Bounds bounds, ForAnotherWindow);

    // Shows it inside `parent`, another process's HWND or X11 window id, at the parent's top left
    // corner, `width` by `height` of the screen's own pixels. False when that window is not there.
    bool embedIn (std::int64_t parent, int width, int height);
    void resizeEmbedded (int width, int height);
    // Takes it out again and out of sight, with everything in it kept for the next embedIn.
    void leaveParent();
    ~AppWindow();

    AppWindow (const AppWindow&) = delete;
    AppWindow& operator= (const AppWindow&) = delete;

    void setTitle (const std::string& title);

    void setBounds (Bounds bounds);
    Bounds getBounds() const;

    // The size of what is inside the frame; the frame grows around it.
    void setContentSize (int width, int height);
    void setMinimumSize (int width, int height);
    void setResizable (bool resizable);

    void setVisible (bool visible);
    bool isVisible() const;

    // Moves the window to the middle of the screen it is on.
    void centre();

    // The part of the screen the window is on that windows may use: the screen less its task bar,
    // dock or menu bar, in the units and from the corner getBounds uses. Empty when there is none.
    Bounds workArea() const;

    // How much wider and taller the window is than its inside: its frame and title bar, in logical
    // units. Linux: { 0, 0 } until the window manager has framed the window (it is shown).
    struct FrameSize { int width = 0, height = 0; };
    FrameSize frameSize() const;
    void toFront();

    // Fills the window with a web view (or any native view: an HWND, a GtkWidget*, an NSView*).
    // The view follows the window's size. The view stays owned by whoever made it.
    void setContent (WebView& view);
    void setContent (void* nativeView);

    // HWND on Windows, GtkWindow* on Linux, NSWindow* on macOS.
    void* nativeHandle() const;

    // What another process makes a child window of: the HWND on Windows, the X11 window id on
    // Linux (0 when GTK is not on X11), the content NSView* on macOS.
    std::int64_t embeddingHandle() const;

    // The close button (or the system's close: Alt+F4, the dock's Quit on macOS).
    std::function<void()> onCloseRequested;

    // The user's session is ending (Windows: logoff, restart, shutdown) and the program is about
    // to be ended without the close button being asked. Called once, on the main thread; save
    // what must not be lost before returning. Never called on Linux or macOS, where the session's
    // end arrives as a signal (SIGTERM) or the application's terminate request instead.
    std::function<void()> onSessionEnding;

    // The size inside the frame changed, in logical units.
    std::function<void (int width, int height)> onResized;

    struct Impl;

private:
    std::unique_ptr<Impl> impl;
};

} // namespace cw
