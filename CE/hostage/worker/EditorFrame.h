#pragma once

// EditorFrame — the native window the live worker shows a plug-in's editor in, ours (Modus
// Operandi plan, step 14). An X11 window on Linux (on the worker's own connection, MessageLoop),
// an HWND on Windows. It is made as a CHILD of the window HoSTage names (its pane or its floating
// window, which belong to another process), as the old worker's editor frame was; given no parent,
// or one that is gone, it is a top-level window of its own. The plug-in's view goes inside it.
// On macOS (EditorFrameMac.mm) it is always a window of the worker's own, since no process's view
// can hold another's; its handle is the window's content view, an NSView.
//
// Message thread only.

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace conspire::host::worker
{

/** One input event forwarded from HoSTage (the proxy's sendEditorInput): the fields its JSON
    carries. `kind` is down, up, drag, move, wheel, keyDown or keyUp; x and y are in the frame. */
struct EditorInputEvent
{
    std::string kind;
    double x = 0.0, y = 0.0;
    double dx = 0.0, dy = 0.0;
    bool right = false;
    int clicks = 1;
    std::string text;
    int keyCode = 0;
};

/** X11: an error on any connection of this process (the plug-in's own included) is noted and
    ignored rather than ending the process, as Xlib's default handler does. A vendor editor on a
    display with no window manager asks for atoms that are not there; that must not kill the
    worker. Elsewhere it does nothing. Called once, before the plug-in is loaded. */
void keepWindowSystemErrorsQuiet();

class EditorFrame
{
public:
    EditorFrame() = default;
    ~EditorFrame() { destroy(); }
    EditorFrame (const EditorFrame&) = delete;
    EditorFrame& operator= (const EditorFrame&) = delete;

    /** Makes the window, `width` x `height`, inside `parent` (0: a top-level window). */
    bool create (std::uintptr_t parent, int width, int height, const std::string& title);
    void destroy();

    bool isValid() const;
    std::uintptr_t handle() const noexcept { return window; }

    /** Moves the window into another parent (0: parks it, out of sight, keeping the editor). */
    bool setParent (std::uintptr_t parent);
    void setSize (int width, int height);
    /** Whether the user may size the window (the plug-in's view can follow it). A window of its
        own takes it as the window system's word: no border to drag on Windows, the smallest and
        largest size its current one on X11, no resize corner on macOS. A child of HoSTage's
        window is sized with that window, which HoSTage makes fixed or not on the same word
        (the editor status's "resizable"). */
    void setResizable (bool canResize);
    bool isResizable() const noexcept { return resizable; }
    void setVisible (bool visible);
    /** Off screen until HoSTage places it (Windows; elsewhere nothing). */
    void moveOffscreen();

    /** Delivers an input event to the window under its point, inside the plug-in's view. */
    void sendInput (const EditorInputEvent& event);

    /** Called when something other than setSize() gives the window a new size, with that size:
        the user dragging its border, or HoSTage sizing the window it sits in. Its own resize
        event on each system: ConfigureNotify on X11, WM_SIZE on Windows, the window delegate's
        windowDidResize on macOS. A size setSize() asked is never reported, so an answer to it
        (a plug-in that asked for a size, a frame snapped to the size a plug-in chose) does not
        come back round. */
    std::function<void (int width, int height)> onResized;

    /** The window system's word that the window now has this size (EditorFrame.cpp's own event
        handling calls it; onResized hears the ones it did not ask for). */
    void sizeChanged (int width, int height);

private:
    std::uintptr_t window = 0;
    int knownWidth = 0, knownHeight = 0;
    std::vector<std::pair<int, int>> ownSizes;   // X11: sizes asked by setSize() not yet confirmed
    bool settingSize = false;                    // Windows, macOS: inside setSize()
    bool resizable = false;
    bool topLevel = false;                       // X11: a window of its own, not a child of HoSTage's
};

} // namespace conspire::host::worker
